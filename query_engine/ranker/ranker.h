#pragma once
#include "types.h"
#include <pthread.h>
#include <unistd.h>
#include <lock.h>
#include <atomic>
#include <vector>
#include <queue>
#include <algorithm>
#include <StringLib.h>
#include <VectorLib.h>

//NOTE: SET THIS MANUALLY
extern const uint64_t TIMELIMIT = 0;

class CalculateScore {

    uint32_t operator()(PageObject &page1, PageObject &page2);

};



class QueryRanker {
  private:
    std::atomic<bool> is_dead;
    Self::string flattened_query;
    
    Self::Mutex buffer_mutex;
    Self::CV buffer_cv;
    
    //Intermediate page objects inserted in buffer to calculate dynamic score
    Self::vector<PageObject> buffer;

    //After dynamic score calculated, they are pushed to the priority queue
    std::priority_queue<PageObject, std::vector<PageObject>, CalculateScore> pq;

  public:

    QueryRanker(Self::string &query);


    /*
    This function will pop an PageObject from the buffer, calculate its score,
    and then push it into the pq to be ranked. 
    */
    void populate();

    void start_query();
    void push_page(PageObject &&page);
    void stop_query();
    std::vector<PageObject> get_results(uint32_t num_results);
};