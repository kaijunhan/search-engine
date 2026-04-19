#pragma once
#include "circular_buffer.h"
#include "types.h"
#include <PageObject.h>
#include <PriorityQueueLib.h>
#include <StringLib.h>
#include <VectorLib.h>
#include <atomic>
#include <chrono>
#include <lock.h>
#include <pthread.h>
#include <unistd.h>
#include <Common.h>

// NOTE: SET THIS MANUALLY (seconds)
inline constexpr uint64_t TIMELIMIT = 1;

struct RankedDocument {
    Self::string_view url;
    Self::vector<Self::string_view> title;
    Self::vector<Self::string_view> description;
    float score;

    // Keeps the shared pointer of the IndexedLinkView inside the page object in scope
    // This is necessary so the above string views stay valid
    // Alternatively, we could get rid of this and just store values directly instead of views
    Self::UniquePtr<PageObject> page;

    RankedDocument(const Self::string_view &u, const float s, Self::UniquePtr<PageObject> &&p)
        : url(u), score(s), page(std::move(p)), description() {}
};

class CalculateScore {
  public:
    bool operator()(const Self::UniquePtr<RankedDocument> &page1,
                    const Self::UniquePtr<RankedDocument> &page2);
};

class QueryRanker {
  private:
    std::atomic<size_t> num_constraint_solvers_working;
    std::atomic<size_t> num_currently_computing_score;
    Self::CV done_cv;

    std::atomic<bool> is_dead;
    Self::string flattened_query;

    Self::Mutex buffer_mutex;
    
    Self::CV buffer_cv;

    Self::Mutex pq_mutex;

    Self::vector<pthread_t> threads;

    const uint16_t ranker_size;

    // Intermediate page objects inserted in buffer to calculate dynamic score
    CircularBuffer<Self::UniquePtr<PageObject>> buffer;

    // After dynamic score calculated, they are pushed to the priority queue
    Self::priority_queue<Self::UniquePtr<RankedDocument>, CalculateScore> pq;

    // Needed to dedupe titles
    Self::UniquePtr<Self::HashSet<uint64_t>> seen_title_hashes;

  public:
    QueryRanker(const Self::string &query, size_t num_chunks, uint16_t pool_size = 1,
                uint16_t num_results = 100);

    /*
    This function will pop an PageObject from the buffer, calculate its score,
    and then push it into the pq to be ranked.
    */
    void populate();
    void push_page(Self::UniquePtr<PageObject> &&page_ptr);
    Self::vector<Self::UniquePtr<RankedDocument>> get_results();

    bool alive() const;

    void dec_num_solvers();
    void start_timer();
};