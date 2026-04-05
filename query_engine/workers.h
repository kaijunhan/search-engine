#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "ranker.h"
#include <atomic>
#include <cstddef>
#include <pthread.h>
#include "smart_ptr.h"

constexpr uint32_t MAX_RESULTS = 100;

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

void *worker_thread(void *arg);

extern Self::vector<Self::string> index_locations;

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);

void *handle_request(void *arg);