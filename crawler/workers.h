#pragma once

#include "BloomFilter.h"
#include "HashTable.h"
#include "checkpoint_manager.h"
#include "dns_cache.h"
#include "epoll_crawler.h"
#include "frontier/frontier_store.h"
#include "selection_queues.h"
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

    alignas(64) Self::Mutex frontier_bloom_mutex;
    Bloomfilter frontier_bloom_filter;

    alignas(64) CheckpointManager checkpoint_manager;

    alignas(64) EPollCrawlResultQueues result_queues;

    alignas(64) DNSCache dns_cache;

    const Self::HashTable<Self::string, bool> banned_domain_list;
};

//////////////////////////  worker threads //////////////////////////////////
struct ThreadArgs {
    int tid;
    const Config config;
    SharedState &shared_state;
    int shutdown_fd; // to trigger shutdown when done
};

// pull from result_queues and push into checkpoint_manager for disk writing
void *workerThread(void *arg);

/////////////////////////////////END/////////////////////////////////////////
