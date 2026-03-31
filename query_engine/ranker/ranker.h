#pragma once
#include "types.h"
#include <pthread.h>
#include <unistd.h>
#include <lock.h>
#include <atomic>
#include <StringLib.h>
#include <VectorLib.h>
#include <PageObject.h>
#include <PriorityQueueLib.h>

//NOTE: SET THIS MANUALLY
extern const uint64_t TIMELIMIT = 0;

class CalculateScore {
  public:
    uint32_t operator()(Self::UniquePtr<PageObject> &page1, Self::UniquePtr<PageObject> &page2);

};

// Note: I switched from directly storing vectors of page objects to unique pointers of them so it can compile


class QueryRanker {
  private:
    std::atomic<bool> is_dead;
    Self::string flattened_query;
    
    Self::Mutex buffer_mutex;
    Self::CV buffer_cv;
    
    //Intermediate page objects inserted in buffer to calculate dynamic score
    Self::vector<Self::UniquePtr<PageObject>> buffer;

    //After dynamic score calculated, they are pushed to the priority queue
    Self::priority_queue<Self::UniquePtr<PageObject>, CalculateScore> pq;

  public:

    QueryRanker(Self::string &query);


    /*
    This function will pop an PageObject from the buffer, calculate its score,
    and then push it into the pq to be ranked. 
    */
    void populate();

    void start_query();
    void push_page(Self::UniquePtr<PageObject> &&page_ptr);
    void stop_query();
    std::vector<Self::UniquePtr<PageObject>> get_results(uint32_t num_results);
};