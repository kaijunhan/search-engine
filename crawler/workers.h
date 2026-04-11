#pragma once

#include "BloomFilter.h"
#include "checkpoint_manager.h"
#include "connection_cache.h"
#include "dns_cache.h"
#include "frontier/frontier_store.h"
#include "hostname_penalty_cache.h"
#include "robots_cache.h"
#include "selection_queues.h"
#include "types.h"
#include <netdb.h>
#include <sys/poll.h>

/**
Represents shared state between epoll crawlers
*/
struct SharedEpollState {
    alignas(L1CacheSize) ConnectionCache connection_cache; // to cache reusable sockets
    alignas(L1CacheSize) DNSCache dns_cache;               // to cache lookups
    alignas(L1CacheSize) RobotsCache robots_cache;         // to cache robots lookups
};

enum class EncodingType {
    None,
    Chunked,
    Gzip,
    ChunkedGzip,
};

struct EPollCrawlResult {
    EncodingType enc_type;
    ContentType con_type;
    DiscoveredLink link;
    Self::string content;
};

struct alignas(L1CacheSize) EPollCrawlResultQueue {
    Self::Mutex mutex;
    Self::CV cv;
    CircularBuffer<EPollCrawlResult> results;
    std::atomic<size_t> approx_size;
    bool stopped;
    EPollCrawlResultQueue() : results(max_result_queue_size), approx_size(0), stopped(false) {}
};

struct EPollCrawlResultQueues {
    EPollCrawlResultQueue queues[num_worker_threads];
};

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

    alignas(L1CacheSize) HostnamePenaltyCache host_penalty_cache;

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
