#include "ranker.h"
#include "tokenstream.h"

bool CalculateScore::operator()(const Self::UniquePtr<RankedDocument> &page1,
                                const Self::UniquePtr<RankedDocument> &page2) {

    return page1->score > page2->score;
}


void QueryRanker::populate() {

    while (!is_dead) {
        Self::LockGuard guard(buffer_mutex);

        while (!buffer.size()) {
            buffer_cv.wait(buffer_mutex);
            if(is_dead) { // all threads that are sleeping and waiting should exit if ranker no longer live
                return;
            }
        }

        Self::UniquePtr<PageObject> matched_page = std::move(buffer.pull());

        Self::UniquePtr<RankedDocument> result = Self::UniquePtr<RankedDocument>::make(
            matched_page->get_link_data().link, matched_page->calculate_score(flattened_query),
            std::move(matched_page));
        pq.push(std::move(result));

        if(pq.size() > ranker_size) {
            pq.pop(); // this will maintain a pq of size ranker_size
        }

    }
}

void *populate_helper(void *arg) {

    QueryRanker *ranker = reinterpret_cast<QueryRanker *>(arg);
    ranker->populate();

    return nullptr;
}

QueryRanker::QueryRanker(const Self::string &query, uint16_t pool_size, uint16_t num_results)
    : is_dead(false), THREAD_POOL_SIZE(pool_size), ranker_size(num_results) {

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

    /*
    Note: The reason why QueryRanker::populate() wasn't passed directly was
    because member function calls implicitly have 'this' ptr passed, which
    pthread doesn't know how to handle, hence this get around.
    */
    Self::vector<pthread_t> threads(THREAD_POOL_SIZE);
    for(uint16_t i = 0; i < THREAD_POOL_SIZE; ++i) {
        pthread_create(threads.data() + i, NULL, populate_helper, this);
    }

}


void QueryRanker::push_page(Self::UniquePtr<PageObject> &&page_ptr) {
    if (!is_dead) {
        buffer_mutex.lock();
        buffer.emplace(std::move(page_ptr));
        buffer_mutex.unlock();
        buffer_cv.signal();
    }
}



std::vector<Self::UniquePtr<RankedDocument>> QueryRanker::get_results() {

    std::vector<Self::UniquePtr<RankedDocument>> results;
    Self::LockGuard guard(buffer_mutex);
    
    is_dead = true;
    buffer_cv.broadcast();

    while(pq.size() > 0) {
        results.emplace_back(std::move(pq.pop()));
    }

    return results;
}