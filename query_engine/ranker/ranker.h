#pragma once
#include "types.h"
#include <PageObject.h>
#include <PriorityQueueLib.h>
#include <StringLib.h>
#include <VectorLib.h>
#include <atomic>
#include <lock.h>
#include <pthread.h>
#include <unistd.h>

// NOTE: SET THIS MANUALLY
inline constexpr uint64_t TIMELIMIT = 0;

struct RankedDocument {
    Self::string_view url;
    Self::vector<Self::string_view> description;
    int score;
};

class CalculateScore {
  public:
    bool operator()(const Self::UniquePtr<RankedDocument> &page1, const Self::UniquePtr<RankedDocument> &page2);
};

// Note: I switched from directly storing vectors of page objects to unique pointers of them so it
// can compile

class QueryRanker {
  private:
    std::atomic<bool> is_dead;
    Self::string flattened_query;

    Self::Mutex buffer_mutex;
    Self::CV buffer_cv;

    // Intermediate page objects inserted in buffer to calculate dynamic score
    Self::vector<Self::UniquePtr<PageObject>> buffer;

    // Keeps the unique pointers in scope so the PageObjects stay alive
    // This is necessary so the shared pointers don't fall out of scope, rendering string views invalid
    Self::vector<Self::UniquePtr<PageObject>> buffer_done;

    // After dynamic score calculated, they are pushed to the priority queue
    Self::priority_queue<Self::UniquePtr<RankedDocument>, CalculateScore> pq;

  public:
    QueryRanker(const Self::string &query);

    /*
    This function will pop an PageObject from the buffer, calculate its score,
    and then push it into the pq to be ranked.
    */
    void populate();

    void start_query();
    void push_page(Self::UniquePtr<PageObject> &&page_ptr);
    void stop_query();
    std::vector<Self::UniquePtr<RankedDocument>> get_results(uint32_t num_results);
};