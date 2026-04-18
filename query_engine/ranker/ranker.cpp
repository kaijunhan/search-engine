#include "ranker.h"
#include "tokenstream.h"

static uint64_t strHashSV(const Self::string_view &s) { return strHash(s); }

bool CalculateScore::operator()(const Self::UniquePtr<RankedDocument> &page1,
                                const Self::UniquePtr<RankedDocument> &page2) {

    return page1->score < page2->score;
}

void QueryRanker::populate() {

    while (!is_dead) {
        Self::UniquePtr<PageObject> matched_page;

        {
            Self::LockGuard guard(buffer_mutex);

            while (!buffer.size() && !is_dead && num_constraint_solvers_working > 0) {
                buffer_cv.wait(buffer_mutex);
            }
            if (is_dead || (buffer.size() == 0 && num_constraint_solvers_working == 0)) {
                return;
            }

            matched_page = std::move(buffer.pull());
        }
        {
            Self::LockGuard pq_guard(pq_mutex);
            if (seen_title_hashes->contains(matched_page->get_title_hash())) {
                continue;
            }
            ++num_currently_computing_score;
            seen_title_hashes->insert(matched_page->get_title_hash());
        }

        Self::UniquePtr<RankedDocument> result = Self::UniquePtr<RankedDocument>::make(
            matched_page->get_link_data().link, matched_page->calculate_score(flattened_query),
            std::move(matched_page));

        LinksView::TitleAndDesc title_desc = result->page->get_title_and_description();
        result->title = std::move(title_desc.title);
        result->description = std::move(title_desc.desc);

        {
            Self::LockGuard pq_guard(pq_mutex);
            pq.push(std::move(result));
            if (pq.size() > ranker_size) {
                pq.pop();
            }

            --num_currently_computing_score;
        }
        // Only broadcast when work count changes to zero
        if (num_currently_computing_score == 0 && (num_constraint_solvers_working == 0 && !buffer.size())) {
            Self::LockGuard pq_guard(pq_mutex);
            done_cv.broadcast();
        }
    }
}

void *populate_helper(void *arg) {

    QueryRanker *ranker = reinterpret_cast<QueryRanker *>(arg);
    ranker->populate();

    return nullptr;
}

QueryRanker::QueryRanker(const Self::string &query, size_t num_constraint_solvers,
                         uint16_t pool_size, uint16_t num_results)
    : is_dead(false), threads(pool_size), ranker_size(num_results),
      num_constraint_solvers_working(num_constraint_solvers), num_currently_computing_score(0),
      seen_title_hashes(
          Self::UniquePtr<Self::HashSet<uint64_t>>::make(basicEqual<uint64_t>, echoHash, 10000)) {

    TokenStream stream(query);
    Self::string token;

    while (!stream.empty()) {
        if (stream.TryToTakeWord(token)) {
            flattened_query += token;
            flattened_query += " ";
        } else {
            stream.TryToTakeNonWord(token);
        }
    }
    if (!flattened_query.empty()) {
        // Extra tailing space
        flattened_query.popBack();
    }

    /*
    Note: The reason why QueryRanker::populate() wasn't passed directly was
    because member function calls implicitly have 'this' ptr passed, which
    pthread doesn't know how to handle, hence this get around.
    */
    for (uint16_t i = 0; i < threads.size(); ++i) {
        pthread_create(threads.data() + i, NULL, populate_helper, this);
    }
}

void QueryRanker::push_page(Self::UniquePtr<PageObject> &&page_ptr) {
    Self::LockGuard guard(buffer_mutex);
    if (is_dead) {
        return;
    }
    buffer.emplace(std::move(page_ptr));
    buffer_cv.signal();
}

Self::vector<Self::UniquePtr<RankedDocument>> QueryRanker::get_results() {
    Self::vector<Self::UniquePtr<RankedDocument>> result(pq.size());

    Self::LockGuard guard(pq_mutex);

    while (pq.size() > 0) {
        const auto index = pq.size();
        result[index - 1] = std::move(pq.pop());
    }
    buffer_cv.broadcast();
    done_cv.broadcast();

    return result;
}

bool QueryRanker::alive() const { return !is_dead; }

void QueryRanker::dec_num_solvers() {
    if (--num_constraint_solvers_working == 0) {
        {
            Self::LockGuard guard(buffer_mutex);
            buffer_cv.broadcast();
        }
        {
            Self::LockGuard guard(pq_mutex);
            done_cv.broadcast();
        }
    }
}

void QueryRanker::start_timer() {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(TIMELIMIT);

    {
        Self::LockGuard guard(pq_mutex);
        while (num_constraint_solvers_working > 0 || buffer.size() ||
               num_currently_computing_score > 0) {
            auto now = std::chrono::steady_clock::now();
            auto remaining_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();

            if (remaining_ms <= 0 ||
                !done_cv.wait_for(pq_mutex, static_cast<int>(remaining_ms))) { // False means timed out
                break;
            }
        }

        is_dead = true;
    }
    {
        Self::LockGuard guard(buffer_mutex);
        buffer_cv.broadcast();
    }

    for (uint16_t i = 0; i < threads.size(); ++i) {
        pthread_join(threads[i], nullptr);
    }
}