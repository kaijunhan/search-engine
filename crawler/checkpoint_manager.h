#pragma once

#include "BloomFilter.h"
#include "StringLib.h"
#include "config.h"
#include "disk_queue.h"
#include "link_data.h"
#include "lock.h"
#include "parsed_html_data.h"
#include "parsers/HtmlParser.h"
#include "signals.h"
#include "types.h"
#include <arpa/inet.h>
#include <atomic>
#include <cstdint>
#include <dirent.h>
#include <spdlog/spdlog.h>

struct alignas(L1CacheSize) BucketWriters {
    Self::Mutex mutex;
    DiskQueue<ParsedHTMLData, uint32_t> disk_writer;
    Bloomfilter bloom; // periodically write to disk
    uint16_t latest_bf_checkpoint_num;
    uint32_t num_links_crawled;
    const Self::string writer_folder;
    const Self::string bloom_folder;

    BucketWriters(const Self::string &bloom_folder, const Self::string &writer_folder,
                  int num_bloom_obj);
    void writeBloomSnapshot();

  private:
    Self::string getBfCheckpointPath(uint16_t n) const;
    Self::string getChunkPath(uint16_t n) const;
};

/**
Owns all shared disk state, used to checkpoint correctly with multiple buckets and bloom_filters
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg);

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(HtmlParser &&parser, StoredLink &&discovered_link,
                               uint32_t gzip_size);

    void save();

    void printStats();

  private:
    // this increases throughput and memory
    Self::UniquePtr<BucketWriters> disk_writers[num_disc_buckets];

    alignas(L1CacheSize) std::atomic<uint32_t> num_links_crawled;

    const Config &config;
};