#pragma once

#include "StringLib.h"
#include "circular_buffer.h"
#include "config.h"
#include "indexer/indexer.h"
#include "parsed_html_data.h"
#include "signals.h"
#include "types.h"
#include "BloomFilter.h"
#include <arpa/inet.h>
#include <cstdint>
#include <dirent.h>
// #include <spdlog/spdlog.h>

struct alignas(64) BucketIndexNums {
    uint32_t index;
};

struct alignas(64) ChunkWriters {
    bool was_force_saved;

    uint16_t curr_chunk_num; // curr index chunk number to write out
    uint32_t num_links_in_chunk; // number of links indexed for the chunk so far 
    Self::string write_folder; 
    Self::string tier_name;

    BucketIndexNums checkpoint_indices[num_disc_buckets]; // added for checkpointing
    Bloomfilter curr_bloom; // bloom filter for saving links indexed 
    IndexChunkWriter index; 

    ChunkWriters(uint32_t expected_num_links, uint32_t bloom_size, double bloom_fp_rate, uint16_t curr_chunk, Self::string& write_path, Self::string& tier) 
    : index(expected_num_links), curr_chunk_num(curr_chunk), was_force_saved(false), curr_bloom(bloom_size, bloom_fp_rate), num_links_in_chunk(0), write_folder(write_path), tier_name(tier)  
    {   
    }

    Self::string getBfCheckpointPath(Self::string curr_folder, uint16_t n) const;

    Self::string getIndicesPath(Self::string curr_folder, uint16_t n) const;

    void save(); // call this when writer thread is finished with one index chunk BEFORE WRITING
                    // OUT TO DISK

    void restore(); // read and restore from metadata file
};


/**
Owns all shared indexing state, used to checkpoint correctly with index tiers and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Config &cfg);

    /**
     * Saves any existing chunks if exceeds threshold of filled (0.0 - 1.0)
     * NOTE: is NOT thread-safe
     */
    void forceSave(double threshold);

    void printStats();

    // TODO: provide writer thread with a function that checkpoints
    static void *readerThread(void *arg);

    static void *writerThread(void *arg);

  private:
    friend struct ChunkWriters;

    bool force_saved;
    alignas(64) std::atomic<uint32_t> num_chunks_written;
    alignas(64) std::atomic<uint32_t> num_pages_indexed;

    const Config &config;

    struct readData {
        int bucket_id; // this is the reader thread tid
        int read_index; // this is just the bucket read_index
        ParsedHTMLDataView data_view;
    };

    CircularBuffer<readData> tiered_queues[num_writer_threads]; // reader pushes here, writer pulls from here 

    BucketIndexNums read_indices[num_disc_buckets];             // for reader thread 

    // ChunkWriters writers[num_writer_threads];                    // all the data needed by writer thread
    Self::vector<ChunkWriters> writers;

    static inline const Self::string tier_folders[static_cast<int>(LinkTierList::Valid_Count)] = {
        "S_tier", "A_tier", "B_tier", "C_tier", "D_tier"};

    // static inline const Self::string bloom_name = "bloom.dat";

    void checkAndCreateFolder(const Self::string &folder);
};