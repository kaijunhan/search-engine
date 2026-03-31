#include "ranker.h"
#include "tokenstream.h"

bool CalculateScore::operator()(const Self::UniquePtr<RankedDocument> &page1,
                                    const Self::UniquePtr<RankedDocument> &page2) {

    /*
    TODO: Account for case when they are equal
    */

    return page1->score < page2->score;
}

void *start_timer(void *arg) {
    if (TIMELIMIT > 0) {
        sleep(TIMELIMIT);
        auto is_dead = reinterpret_cast<std::atomic<bool> *>(arg);
        *is_dead = true;
    }
    return nullptr;
}

void QueryRanker::populate() {

    while (!is_dead) {
        buffer_mutex.lock();

        while (buffer.empty()) {
            buffer_cv.wait(buffer_mutex);
        }

        buffer_done.emplaceBack(std::move(buffer.back()));
        buffer.popBack();
        const Self::UniquePtr<PageObject>& matched_page = buffer_done.back();

        Self::UniquePtr<RankedDocument> result = Self::UniquePtr<RankedDocument>::make();
        result->score = matched_page->calculate_score(flattened_query);
        result->url = matched_page->get_link_data().link;
        pq.push(std::move(result));

        buffer_mutex.unlock();
    }
}

void *populate_helper(void *arg) {

    QueryRanker *ranker = reinterpret_cast<QueryRanker *>(arg);
    ranker->populate();

    return nullptr;
}

QueryRanker::QueryRanker(const Self::string &query) {

    TokenStream stream(query);
    Self::string token;

    while(!stream.empty()) {
        if(stream.TryToTakeWord(token)) {
            flattened_query += token;
            flattened_query += " ";
        } else {
            stream.TryToTakeNonWord(token);
        }
    }

    pthread_t populate_thread;
    /*
    Note: The reason why QueryRanker::populate() wasn't passed directly was
    because member function calls implicitly have 'this' ptr passed, which
    pthread doesn't know how to handle, hence this get around.
    */
    pthread_create(&populate_thread, NULL, populate_helper, this);
}

/*
NOTE:
If our search engine is having resource issues, then consider not creating
a new thread and instead using one thread to keep track of time.
*/
void QueryRanker::start_query() {
    pthread_t timer_thread;
    pthread_create(&timer_thread, NULL, start_timer, &is_dead);
}

void QueryRanker::push_page(Self::UniquePtr<PageObject> &&page_ptr) {
    if (!is_dead) {
        buffer_mutex.lock();
        buffer.emplaceBack(std::move(page_ptr));
        buffer_mutex.unlock();
        buffer_cv.signal();
    }
}

void QueryRanker::stop_query() {
    is_dead = true;
    // TODO: Signal a CV if need be for the front end
}

std::vector<Self::UniquePtr<RankedDocument>> QueryRanker::get_results(uint32_t num_results) {

    std::vector<Self::UniquePtr<RankedDocument>> results;

    uint32_t pq_len = pq.size();

    for (int i = 0; i < std::min(num_results, pq_len); ++i) {
        results.emplace_back(std::move(pq.pop()));
    }

    return results;
}