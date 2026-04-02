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
    while (true) {
        buffer_mutex.lock();

        while (buffer.empty() && !is_dead) {
            buffer_cv.wait(buffer_mutex);
        }
        if (is_dead && buffer.empty()) {
            buffer_mutex.unlock();
            break;
        }

        Self::UniquePtr<PageObject> matched_page = buffer.popBack();
        buffer_mutex.unlock();

        Self::UniquePtr<RankedDocument> result = Self::UniquePtr<RankedDocument>::make(
            matched_page->get_link_data().link,
            matched_page->calculate_score(flattened_query),
            std::move(matched_page)
        );

        pq_mutex.lock();
        pq.push(std::move(result));
        pq_mutex.unlock();
    }
}

void *populate_helper(void *arg) {

    QueryRanker *ranker = reinterpret_cast<QueryRanker *>(arg);
    ranker->populate();

    return nullptr;
}

QueryRanker::QueryRanker(const Self::string &query): is_dead(false) {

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
    /*
    Note: The reason why QueryRanker::populate() wasn't passed directly was
    because member function calls implicitly have 'this' ptr passed, which
    pthread doesn't know how to handle, hence this get around.
    */
    pthread_create(&populate_thread, NULL, populate_helper, this);
    populate_thread_started = true;
}

/*
NOTE:
If our search engine is having resource issues, then consider not creating
a new thread and instead using one thread to keep track of time.
*/
void QueryRanker::start_query() {
    pthread_create(&timer_thread, NULL, start_timer, &is_dead);
    timer_thread_started = true;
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

Self::vector<Self::UniquePtr<RankedDocument>> QueryRanker::get_results(uint32_t num_results) {

    Self::vector<Self::UniquePtr<RankedDocument>> results;

    pq_mutex.lock();
    uint32_t pq_len = pq.size();

    for (int i = 0; i < std::min(num_results, pq_len); ++i) {
        results.emplaceBack(std::move(pq.pop()));
    }
    pq_mutex.unlock();

    return results;
}

QueryRanker::~QueryRanker(){
    stop_query();
    if (populate_thread_started){
        pthread_join(populate_thread, nullptr);
    }
    if (timer_thread_started){
        pthread_join(timer_thread, nullptr);
    }
}