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
    Self::vector<Self::string_view> description; // TODO: Fill in
    uint32_t score;

    // Keeps the shared pointer of the IndexedLinkView inside the page object in scope
    // This is necessary so the above string views stay valid
    // Alternatively, we could get rid of this and just store values directly instead of views
    Self::UniquePtr<PageObject> page;

    RankedDocument(const Self::string_view& u, const uint32_t s, Self::UniquePtr<PageObject>&& p):
      url(u), score(s), page(std::move(p)), description() {}
};

class CalculateScore {
  public:
    bool operator()(const Self::UniquePtr<RankedDocument> &page1, const Self::UniquePtr<RankedDocument> &page2);
};

class QueryRanker {
  private:
    std::atomic<bool> is_dead;
    Self::string flattened_query;

    Self::Mutex pq_mutex;
    Self::Mutex buffer_mutex;
    Self::CV buffer_cv;

    // Intermediate page objects inserted in buffer to calculate dynamic score
    Self::vector<Self::UniquePtr<PageObject>> buffer;

    // After dynamic score calculated, they are pushed to the priority queue
    Self::priority_queue<Self::UniquePtr<RankedDocument>, CalculateScore> pq;

    pthread_t populate_thread{};
    pthread_t timer_thread{};
    bool populate_thread_started = false;
    bool timer_thread_started = false;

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
    Self::vector<Self::UniquePtr<RankedDocument>> get_results(uint32_t num_results);

    ~QueryRanker();
};