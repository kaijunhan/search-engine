#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "ranker.h"
#include "smart_ptr.h"
#include <atomic>
#include <cstddef>
#include <pthread.h>

constexpr uint32_t MAX_RESULTS = 100;
constexpr size_t REQUEST_POOL_SIZE = 32;

struct RequestQueue {
    static constexpr size_t CAPACITY = 1024;
    int sockets[CAPACITY]{};
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t not_empty = PTHREAD_COND_INITIALIZER;
    pthread_cond_t not_full = PTHREAD_COND_INITIALIZER;

    void push(int socket);
    int pop();
};

struct SearchQuery {
    Self::string key;
    Self::string value;
};

struct SharedState {
    const Self::string *query = nullptr;
    const Self::vector<Self::string> *chunk_paths = nullptr;

    pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;

    // Everything below here should need the mutex to access or write
    std::atomic<size_t> next_chunk_idx{0};
    size_t successful_tasks = 0;
    size_t total_matches = 0;

    // Every process finding results for the same query should use the same ranker
    Self::SharedPtr<QueryRanker> ranker;
};

struct RequestThreadArgs {
    int talk_socket;
    const Self::vector<Self::string> *chunk_paths;
};

struct RemoteRankedResult {
    Self::string url;
    Self::string title;
    Self::string description;
    uint32_t score = 0;
};

struct LocalRankedResults {
    size_t total_matches = 0;
    Self::vector<Self::UniquePtr<RankedDocument>> ranked_results;
};

struct ShardTask {
    Self::string endpoint;
    Self::string query;
    size_t top_k = MAX_RESULTS;
    bool ok = false;
    size_t total_matches = 0;
    Self::vector<RemoteRankedResult> results;
};

void *worker_thread(void *arg);

extern Self::vector<Self::string> index_locations;
extern Self::vector<Self::string> shard_endpoints;
extern bool distributed_query_mode;

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);

void handle_request(int talk_socket);