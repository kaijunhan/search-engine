#pragma once

#include "BloomFilter.h"
#include "HashTable.h"
#include "StringLib.h"
#include "config.h"
#include "hashset.h"
#include "index_config.h"
#include "indexer/indexer.h"
#include "lock.h"
#include "lru_shingles.h"
#include "parsed_html_data.h"
#include "types.h"
#include <arpa/inet.h>
#include <cstdint>
#include <dirent.h>

inline static const Self::string_view bloom_filename = "/bloom.dat";
inline static const Self::string_view read_indices_filename = "/read_indices.dat";

enum class WriteResult {
    NoFlush, // duplicate or chunk not full yet
    Flushed, // chunk was written
    Stop     // global chunk limit reached, caller must exit thread
};

/**
          REQUIRES: pass in folder for chunk
          RETURNS: returns the file path for bloom metadata
      */
const Self::string getBfCheckpointPath(const Self::string &chunk_folder);

/**
    REQUIRES: pass in folder for chunk
    RETURNS: returns the file path for read_indices data
*/
const Self::string getIndicesPath(const Self::string &chunk_folder);

struct alignas(L1CacheSize) BucketIndexNums {
    uint16_t file_num;
    uint32_t file_index;
};

struct alignas(L1CacheSize) ChunkWriters {
    bool was_force_saved;        // read by printStats() only
    uint16_t curr_chunk_num;     // curr index chunk number to write out
    uint32_t num_links_in_chunk; // number of links indexed for the chunk so far

    uint32_t num_links_prev_run = 0;
    uint16_t prev_run_chunks_num = 0;

    Self::Mutex mutex; // for synchronizing access to chunk writer
    Self::string tier_name;

    Bloomfilter curr_bloom; // bloom filter for saving links indexed
    IndexChunkWriter index; // IndexChunkWriter for writing out to disk
    BucketIndexNums checkpoint_indices[num_disc_buckets]; // for crash restart

    LRUShingleCache min_shingles_cache;

    ChunkWriters(uint32_t expected_num_links, uint32_t bloom_size, double bloom_fp_rate,
                 uint16_t curr_chunk, const Self::string &write_path, const Self::string &tier)
        : was_force_saved(false), curr_chunk_num(curr_chunk), num_links_in_chunk(0),
          curr_bloom(bloom_size, bloom_fp_rate), index(expected_num_links), tier_name(tier) {
        for (int i = 0; i < num_disc_buckets; ++i) {
            checkpoint_indices[i].file_num = 0;
            checkpoint_indices[i].file_index = 0;
        }
    }

    /**
        REQUIRES: pass in folder for chunk
        EFFECTS: reads the bloom filter metadata file and restores it to this ChunkWriter
    */
    void
    restoreBloomFilter(const Self::string &chunk_folder); // read and restore from metadata folder

    /**
        REQUIRES: pass in folder for chunk
        EFFECTS: reads the checkpoint indices metadata file and restores it to this ChunkWriter
    */
    BucketIndexNums *restoreCheckPointIndices(const Self::string &chunk_folder, uint16_t chunk_num);

    /**
        EFFECTS: reinitializes the IndexChunkWriter and Bloomfilter. Increments the chunk number and
       resets number of links in chunk
    */
    void reset(const IndexConfig &config);

    /**
        REQUIRES: just the write folder
        RETURNS: returns the folder path for a chunk
    */
    const Self::string getChunkFolderPath(const Self::string &write_folder, uint16_t n) const;

  private:
};

/**
Owns all shared indexing state, used to checkpoint correctly with index tiers and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const IndexConfig &cfg);

    static void *indexThread(void *arg);

    /**
     * Saves any existing chunks during graceful shutdown if the chunk occupancy exceeds threshold
     * of filled (0.0 - 1.0) NOTE: is NOT thread-safe
     */
    void forceSave(double threshold);

    /**
     * EFFECTS: Prints the statistics of a single index build run
     */
    void printStats();

    /**
        EFFECTS: writes out a chunk to disk
        RETURNS: true/false whether the writer thread did write out a chunk
    */
    WriteResult write(uint8_t tid, const ParsedHTMLDataView &data_view);

    /**
        REQUIRES: pass in folder for chunk
        EFFECTS: saves the bloom filter file and checkpoint indices file to a metadata folder for
       this tier
    */
    void
    save_chunk_metadata(const Self::string &chunk_folder, const Self::string tier_name,
                        Bloomfilter &local_bloom,
                        BucketIndexNums *local_indices); // call this when writer thread encounters
                                                         // a full chunk BEFORE WRITING OUT TO DISK
    void checkAndCreateFolder(const Self::string &folder);

  private:
    bool force_saved; // used by printStats() only
    std::atomic<bool> shutdown_signal{false}; 

    alignas(L1CacheSize) std::atomic<uint32_t> num_chunks_written;
    alignas(L1CacheSize) std::atomic<uint32_t> num_pages_indexed;

    const IndexConfig &config;

    BucketIndexNums read_indices[num_disc_buckets]; // for crash restart
    Self::vector<ChunkWriters> writers;

    static inline const Self::string tier_folders[static_cast<int>(LinkTierList::Valid_Count)] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier"};
};
