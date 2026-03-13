#include "ranker.h"

extern uint64_t timelimit;


uint32_t CalculateScore::operator()(PageObject &page1, PageObject &page2) {

    /*
    TODO: Complete the scoring function
    */

    return 0;
}


void* start_timer(void *arg) {
    if(timelimit > 0) {
        sleep(timelimit);
        auto is_dead = reinterpret_cast<std::atomic<bool>*>(arg);
        *is_dead = true;
    }
}


QueryRanker::QueryRanker() : is_dead(false) {}


void QueryRanker::start_query() {
    pthread_t timer_thread;
    pthread_create(&timer_thread, NULL, start_timer, &is_dead);
}

void QueryRanker::push_page(PageObject &&page) {
    if(is_dead) {
        queue_mutex.lock();
        pq.emplace(page);
        queue_mutex.unlock();   
    }
    
}

void QueryRanker::stop_query() {
    is_dead = true;
    //TODO: Signal a CV if need be for the front end
}

std::vector<PageObject> QueryRanker::get_results(uint32_t num_results) {

    std::vector<PageObject> results;

    uint32_t pq_len = pq.size();

    for(int i = 0; i < std::min(num_results, pq_len); ++i) {
        results.emplace_back(pq.top());
        pq.pop();
    }

    return results;
}