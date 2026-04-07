#pragma once

#include "BloomFilter.h"
#include "HashTable.h"
#include "checkpoint_manager.h"
#include "epoll_crawler.h"
#include "frontier/frontier_store.h"
#include "robots_cache.h"
#include "selection_queues.h"
#include "types.h"
#include <netdb.h>
#include <sys/poll.h>

/**
Represents all shared state between threads
Is aligned to 64 to minimize cache line bouncing
*/
struct SharedState {
    FrontierStore &frontier_store;

    SelectionQueues selection_queues;
    static_assert(alignof(SelectionQueues) == 64);

    alignas(L1CacheSize) Self::Mutex frontier_bloom_mutex;
    Bloomfilter frontier_bloom_filter;

    alignas(L1CacheSize) CheckpointManager checkpoint_manager;

    alignas(L1CacheSize) EPollCrawlResultQueues result_queues;

    alignas(L1CacheSize) Self::HashSet<uint64_t> shingles;

    const Self::HashSet<Self::string> banned_domain_list;
};

//////////////////////////  worker threads //////////////////////////////////
struct ThreadArgs {
    int tid;
    const Config &config;
    SharedState &shared_state;
    RobotsCache &robots;
    int shutdown_fd; // to trigger shutdown when done
};

// pull from result_queues and push into checkpoint_manager for disk writing
void *workerThread(void *arg);

/////////////////////////////////END/////////////////////////////////////////
