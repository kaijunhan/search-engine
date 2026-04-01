#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "ranker.h"
#include <atomic>
#include <cstddef>
#include <pthread.h>
#include "smart_ptr.h"

struct SharedState {
    const Self::string *query = nullptr;
    const Self::vector<Self::string> *chunk_paths = nullptr;
    std::atomic<size_t> next_chunk_idx{0};
    pthread_mutex_t result_mutex = PTHREAD_MUTEX_INITIALIZER;
    size_t successful_tasks = 0;
    size_t total_matches = 0;
    Self::vector<Self::UniquePtr<RankedDocument>> ranked_documents;
};

struct RequestThreadArgs {
    int talk_socket;
    const Self::vector<Self::string> *chunk_paths;
};

void *worker_thread(void *arg);

struct SearchQuery {
    Self::string key;
    Self::string value;
};

extern Self::vector<Self::string> index_locations;

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);
void *handle_request(void *arg);