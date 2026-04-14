#pragma once

#include "checkpoint_manager.h"
#include "link_data.h"
#include <netdb.h>
#include <sys/poll.h>

/**
Represents all shared state between threads
Is aligned to 64 to minimize cache line bouncing
*/
struct SharedState {
    CheckpointManager checkpoint_manager; // will have read_folder and tiered_queues
    std::atomic<uint8_t> active_threads{num_index_threads};
};

////////////////////////// indexer worker threads //////////////////////////////////
struct ThreadArgs {
    uint8_t tid;
    SharedState &shared_state;

    ThreadArgs(int t, SharedState &st) : tid(t), shared_state(st) {}
};

const Self::string getBucketPath(const Self::string &curr_folder, uint8_t bucket_id,
                                 uint16_t file_num);

inline std::atomic<size_t> docs_total{0};
inline std::atomic<size_t> docs_rejected{0};

inline void logDocsRejectedStats() {
    SPDLOG_INFO("[insert] docs rejected={}/{} ({:.2f}%)", docs_rejected.load(), docs_total.load(),
                100.0 * docs_rejected.load() / std::max<size_t>(1, docs_total.load()));
}