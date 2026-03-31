#pragma once

#include "BloomFilter.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "config.h"
#include "indexer/indexer.h"
#include "lock.h"
#include "signals.h"
#include "types.h"
#include <arpa/inet.h>
#include <cstdint>
#include <dirent.h>
#include <spdlog/spdlog.h>

struct alignas(64) ChunkWriters {
    Self::Mutex mutex;
    IndexChunkWriter index;
    uint32_t num_links_crawled;
    uint16_t curr_chunk_num;
    uint16_t prev_run_chunk_num;
    Bloomfilter curr_bloom; // accumulates links since last checkpoint
    bool was_force_saved;

    ChunkWriters(const Self::string &folder, uint32_t expected_num_links, uint32_t bloom_size,
                 double bloom_fp_rate)
        : mutex(), index(expected_num_links), curr_chunk_num(0), prev_run_chunk_num(0),
          curr_bloom(bloom_size, bloom_fp_rate), was_force_saved(false) {}
};

struct alignas(64) AggregateBloom {
    Self::Mutex mutex;
    Bloomfilter main_bloom; // accumulates all seen links (except current chunks)
};

/**
Owns all shared indexing state, used to checkpoint correctly with index tiers and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg);

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(HtmlParser &&parser, DiscoveredLink &&discovered_link);

    /**
     * Saves any existing chunks if exceeds threshold of filled (0.0 - 1.0)
     * NOTE: is NOT thread-safe
     */
    void forceSave(double threshold);

    void printStats();

  private:
    Self::vector<ChunkWriters> writers;

    AggregateBloom aggregate;

    alignas(64) std::atomic<uint32_t> num_chunks_written;
    bool force_saved;

    const Self::string folder;
    const Config &config;

    static inline const Self::string tier_folders[static_cast<int>(LinkTierList::Valid_Count)] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier"};

    static inline const Self::string bloom_name = "bloom.dat";

    void checkAndCreateFolder(const Self::string &folder);
};