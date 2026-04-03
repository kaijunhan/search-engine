#pragma once

#include "StringLib.h"
#include "circular_buffer.h"
#include "config.h"
#include "indexer/indexer.h"
#include "parsed_html_data.h"
#include "signals.h"
#include "types.h"
#include <arpa/inet.h>
#include <cstdint>
#include <dirent.h>
#include <spdlog/spdlog.h>

struct alignas(64) ChunkWriters {
    IndexChunkWriter index;
    uint16_t curr_chunk_num; // curr index chunk number to write out

    bool was_force_saved;

    ChunkWriters(const Self::string &folder, uint32_t expected_num_links)
        : index(expected_num_links), curr_chunk_num(0), was_force_saved(false) {}
};

struct alignas(64) BucketIndexNums {
    uint32_t index;
};

/**
Owns all shared indexing state, used to checkpoint correctly with index tiers and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg);

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(ParsedHTMLDataView &&view);

    /**
     * Saves any existing chunks if exceeds threshold of filled (0.0 - 1.0)
     * NOTE: is NOT thread-safe
     */
    void forceSave(double threshold);

    void printStats();

  private:
    BucketIndexNums indices[num_disc_buckets];
    Self::vector<ChunkWriters> writers;

    alignas(64) std::atomic<uint32_t> num_chunks_written;
    bool force_saved;

    const Self::string folder;
    const Config &config;

    CircularBuffer<ParsedHTMLDataView> tiered_queues;

    static inline const Self::string tier_folders[static_cast<int>(LinkTierList::Valid_Count)] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier"};

    void checkAndCreateFolder(const Self::string &folder);
};