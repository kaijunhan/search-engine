#include "checkpoint_manager.h"
#include "BloomFilter.h"
#include "HtmlParser.h"
#include "config.h"
#include "indexer.h"
#include "lock.h"
#include "signals.h"
#include "types.h"
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <stdexcept>

// TODO: find a way to construct checkpointManager without providing default constructor for indexChunkWriter 
//TODO:  check if this assigns a chunkwriter appropriately for indexchunkwriter for tessa to use
// indexchunkwriter is still incomplete need to modify it such that the destructor will reset it so it can be reused

/**
TODO: upon a restart, loop through each index chunk and initialize the read_indices to the minimum of all the arrays of read indices for that bucket
*/
CheckpointManager::CheckpointManager(const Config &cfg)
    : num_chunks_written(0), force_saved(false), config(cfg) {
    
    assert(num_writer_threads ==  static_cast<int>(LinkTierList::Valid_Count));    
    assert(num_reader_threads == num_disc_buckets); 

    auto initTier = [&](const Self::string &tier_name, ChunkWriters &writer) {
        Self::string tier_path = config.write_folder + "/" + tier_name;

        // open the tier path folder, if it doesnt exist, create one
        DIR *dir = opendir(tier_path.cstr());   
        if (!dir) {
            // folder doesn't exist, create it and start fresh
            if (mkdir(tier_path.cstr(), 0755) != 0) {
                throw std::runtime_error(("Failed to create directory: " + tier_path).cstr());
            }
            return;
        }

        // folder exists, scan for chunk numbers
        Self::vector<uint16_t> chunk_nums;
        Self::vector<Self::string> to_delete;
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            // skip . and ..
            if (entry->d_name[0] == '.') {
                continue;
            }
            char *end;
            long num = strtol(entry->d_name, &end, 10);
            if (*end == '\0' && num >= 0) {
                chunk_nums.pushBack(static_cast<uint16_t>(num));
            } else {
                to_delete.pushBack(tier_path + "/" + entry->d_name);
            }
        }
        closedir(dir);

        std::sort(chunk_nums.begin(), chunk_nums.end());

        for (uint16_t i = 0; i < static_cast<uint16_t>(chunk_nums.size()); ++i) {
            if (chunk_nums[i] != i) {
                // incorrect chunk num -> delete this and higher ones
                for (uint16_t j = i; j < static_cast<uint16_t>(chunk_nums.size()); ++j) {
                    to_delete.pushBack(tier_path + "/" + Self::to_string(chunk_nums[j]));
                }
                chunk_nums.resize(i);
                break;
            }
            Self::string chunk_path = tier_path + "/" + Self::to_string(chunk_nums[i]);
            Self::string links_path = chunk_path + "/" + IndexChunkWriter::links_filename;
            FILE *f = fopen(links_path.cstr(), "rb");
            uint32_t magic = 0;
            if (f == nullptr || fread(&magic, sizeof(uint32_t), 1, f) != 1 ||
                magic != IndexChunkWriter::MAGIC_NUM) {
                if (f) {
                    fclose(f);
                }
                for (uint16_t j = i; j < static_cast<uint16_t>(chunk_nums.size()); ++j) {
                    to_delete.pushBack(tier_path + "/" + Self::to_string(chunk_nums[j]));
                }
                chunk_nums.resize(i);
                break;
            }
            fclose(f);
        }
        assert(to_delete.size() <= 1); // there should not be more than one chunk that needs to be deleted (since our program writes chunks out sequentially, upon a crash it should only affect the last chunk )

        for (const auto &path : to_delete) {
            std::filesystem::remove_all(path.cstr());
        }

        if (chunk_nums.empty()) {
            return;
        }

        writer.curr_chunk_num = chunk_nums.size();
    };

    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        writers[i] = ChunkWriters(config.write_folder, cfg.num_links_per_chunk, bloom_size, bloom_fp_rate, 0);
        initTier(tier_folders[i], writers[i]);
    }
}

Self::string ChunkWriters::getBfCheckpointPath(uint16_t n) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "/bloom%06u.dat", n);
    return bloom_folder + buf;
}

Self::string ChunkWriters::getChunkPath(uint16_t n) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "/chunk_%06u.dat", n);
    return writer_folder + buf;
}

/**
* EFFECTS: save the state of current bloom filter and checkpoint indices PLUS reset num_links_in_chunk and increment curr_chunk_num
*/
void ChunkWriters::save() {
    const auto curr_folder =  config.write_folder + tier_folders[tid] + "/metadata";

    Self::string path = getBfCheckpointPath(curr_chunk_num);

    curr_bloom.write(path);
    if (latest_bf_checkpoint_num > 0) {
        remove(getBfCheckpointPath(latest_bf_checkpoint_num).cstr());
    }
    latest_bf_checkpoint_num = next;

    // save the bloom filter
    curr_bloom.write(path);

    // save the checkpoint indices 
    write(checkpoint_indices);

    // update writer thread local variables
    num_links_in_chunk = 0;
    curr_chunk_num++;
}

// called during graceful shutdown of the 
void CheckpointManager::forceSave(double threshold) {
    assert(threshold > 0 && threshold <= 1.0);
    SPDLOG_INFO("[checkpoint_manager] force saving {} tiers",
                static_cast<int>(LinkTierList::Valid_Count));
    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        auto &writer = writers[i];
        if (writer.num_links_in_chunk < threshold * config.num_links_per_chunk) {
            continue;
        }
        const auto chunk_num = writer.curr_chunk_num++;
        const auto curr_folder = config.write_folder + "/" + tier_folders[i] + "/" + Self::to_string(chunk_num);
        SPDLOG_INFO("[checkpoint_manager] force saving tier [{}] chunk {} to {}",
                    tier_folders[i].cstr(), chunk_num, curr_folder.cstr());
        checkAndCreateFolder(curr_folder);
        writer.curr_bloom.write(curr_folder + "/" + bloom_name);
        writer.index.write(curr_folder);
        writer.was_force_saved = true;
        SPDLOG_INFO("[checkpoint_manager] tier [{}] chunk {} force saved", tier_folders[i].cstr(),
                    chunk_num);
    }
    force_saved = true;
    SPDLOG_INFO("[checkpoint_manager] force save complete");
}

void CheckpointManager::printStats() {
    const uint32_t total_chunks = num_chunks_written.load(std::memory_order_relaxed);
    uint32_t total_links_this_run = 0;
    uint32_t total_links_all_time = 0;

    SPDLOG_INFO("=== CheckpointManager Stats ===");
    SPDLOG_INFO("  Target chunks : {}", config.num_chunks);
    SPDLOG_INFO("  Chunks written: {}", total_chunks);

    SPDLOG_INFO("  --- Per-tier breakdown ---");
    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        const auto &writer = writers[i];

        // curr_chunk_num is past the last written chunk
        // if force saved, the last chunk was partial so subtract 1
        const uint32_t full_chunks_all_time =
            writer.was_force_saved ? (writer.curr_chunk_num - 1) : writer.curr_chunk_num;
        const uint32_t full_chunks_this_run =
            writer.was_force_saved ? (writer.curr_chunk_num - writer.prev_run_chunk_num - 1)
                                   : (writer.curr_chunk_num - writer.prev_run_chunk_num);

        // buffered = links in the partial chunk (or current in-memory buffer if not force saved)
        const uint32_t buffered =
            writer.was_force_saved ? writer.num_links_crawled : writer.num_links_crawled;

        const uint32_t tier_this_run = full_chunks_this_run * config.num_links_per_chunk + buffered;
        const uint32_t tier_all_time = full_chunks_all_time * config.num_links_per_chunk + buffered;

        total_links_this_run += tier_this_run;
        total_links_all_time += tier_all_time;

        SPDLOG_INFO("  [{}] chunks flushed: {:>3} (this run) / {:>3} (total){}  buffered: {:>6}  "
                    "links: {:>8} (this run) / {:>8} (total)",
                    tier_folders[i].cstr(), full_chunks_this_run, writer.curr_chunk_num,
                    writer.was_force_saved ? " (last partial)" : "              ", buffered,
                    tier_this_run, tier_all_time);
    }

    SPDLOG_INFO("  --- Bloom filters ---");
    SPDLOG_INFO("  Aggregate bloom — est. occupancy: {}", aggregate.main_bloom.count());
    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        SPDLOG_INFO("  [{}] curr bloom — est. occupancy: {}", tier_folders[i].cstr(),
                    writers[i].curr_bloom.count());
    }

    SPDLOG_INFO("  --- Totals ---");
    SPDLOG_INFO("  Total links indexed this run: {}", total_links_this_run);
    SPDLOG_INFO("  Total links indexed all time: {}", total_links_all_time);
    SPDLOG_INFO("===============================");
}

void CheckpointManager::checkAndCreateFolder(const Self::string &folder) {
    struct stat st;
    if (stat(folder.cstr(), &st) == 0) {
        throw std::runtime_error(
            ("Chunk folder already exists, cleanup from previous run failed: " + folder).cstr());
    }
    if (mkdir(folder.cstr(), 0755) != 0) {
        throw std::runtime_error(("Failed to create chunk folder: " + folder).cstr());
    }
}
