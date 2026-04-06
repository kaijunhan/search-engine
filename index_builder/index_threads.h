#pragma once

#include "checkpoint_manager.h"
#include "config.h"
#include "lock.h"
#include <netdb.h>
#include <sys/poll.h>

// TODO: move thread functions here from checkpoint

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

size_t findTierIdx(ParsedHTMLDataView &view);

void checkAndCreateFolder(const Self::string &folder);
