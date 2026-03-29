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
    Self::Mutex index_mutex;
    IndexChunkWriter index;
    uint16_t curr_chunk_num;
    uint16_t prev_run_chunk_num;

    alignas(64) Self::Mutex bloom_mutex;
    Bloomfilter curr_bloom; // accumulates links since last checkpoint

    ChunkWriters(const Self::string &folder, uint32_t expected_num_links, uint32_t bloom_size,
                 double bloom_fp_rate)
        : index_mutex(), index(expected_num_links), curr_chunk_num(0), prev_run_chunk_num(0),
          bloom_mutex(), curr_bloom(bloom_size, bloom_fp_rate) {}
};

struct alignas(64) AggregateBloom {
    Self::Mutex mutex;
    Bloomfilter main_bloom; // accumulates all seen links (except current chunks)
};

struct alignas(64) CrawlStats {
    Self::Mutex mutex;
    uint64_t num_links_crawled;
};

/**
Owns all shared indexing state, used to checkpoint correctly with index tiers and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg);

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(HtmlParser &&parser, DiscoveredLink &&link_data);

    void forceSave();

    void printStats();

  private:
    Self::vector<ChunkWriters> writers;

    AggregateBloom aggregate;

    CrawlStats stats;

    const Self::string folder;
    const Config &config;
    void saveCheckpoint();

    static inline const Self::string tier_folders[static_cast<int>(LinkTierList::Valid_Count)] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier"};

    static inline const Self::string bloom_name = "bloom.dat";
};