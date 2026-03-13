#pragma once
#include "types.h"
#include <pthread.h>
#include <unistd.h>
#include <lock.h>
#include <atomic>
#include <vector>
#include <queue>
#include <algorithm>

//NOTE: SET THIS MANUALLY
extern const uint64_t TIMELIMIT = 0;

class CalculateScore {

    uint32_t operator()(LinkData &page1, LinkData &page2);

};



class QueryRanker {
  private:
    std::atomic<bool> is_dead;
    Mutex queue_mutex;
    std::priority_queue<LinkData, std::vector<LinkData>, CalculateScore> pq;

  public:

    QueryRanker();


    void start_query();
    void push_page(LinkData &&page);
    void stop_query();
    std::vector<LinkData> get_results(uint32_t num_results);
};