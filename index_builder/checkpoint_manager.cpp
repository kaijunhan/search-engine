#include "checkpoint_manager.h"
#include "BloomFilter.h"
#include "HtmlParser.h"
#include "config.h"
#include "indexer.h"
#include "lock.h"
#include "types.h"
#include <atomic>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <stdexcept>

CheckpointManager::CheckpointManager(const IndexConfig &cfg)
    : num_chunks_written(0), force_saved(false), config(cfg) {

    writers.reserve(static_cast<int>(LinkTierList::Valid_Count)); // one chunk writer per tier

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

        // looping through each chunk folder, grabbing the links.dat ile and checks the MAGIC_NUM,
        // if MAGIC_NUM does not match or is empty, then the program must have crashed at that chunk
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

        for (const auto &path : to_delete) {
            std::filesystem::remove_all(path.cstr());
        }

        if (chunk_nums.empty()) {
            return;
        }

        writer.curr_chunk_num = chunk_nums.size();
    };

    for (int j = 0; j < num_disc_buckets; ++j) {
        read_indices[j].file_num = UINT16_MAX;
        read_indices[j].file_index = UINT32_MAX;
    }

    bool restored_any_checkpoint = false;

    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        writers.emplaceBack(config.num_links_per_chunk, config.bloom_size, bloom_fp_rate, 0,
                            config.write_folder, tier_folders[i]);

        initTier(tier_folders[i], writers[i]);

        // if we did not restart then just continue
        if (writers[i].curr_chunk_num == 0) {
            continue;
        }

        restored_any_checkpoint = true;

        // combine bloom filters from all valid, non-deleted chunks for this tier.
        // initTier() guarantees surviving chunk folders are contiguous: 0..curr_chunk_num-1.
        for (uint16_t chunk_num = 0; chunk_num < writers[i].curr_chunk_num; ++chunk_num) {
            const auto chunk_folder = writers[i].getChunkFolderPath(config.write_folder, chunk_num);
            const auto bloom_path = getBfCheckpointPath(chunk_folder);

            Bloomfilter chunk_bloom(config.bloom_size, bloom_fp_rate);
            if (!chunk_bloom.load(bloom_path)) {
                throw std::runtime_error(
                    ("Failed to load bloom filter from: " + bloom_path).cstr());
            }
            writers[i].curr_bloom.combine(chunk_bloom);
        }

        const uint16_t restart_chunk_num = writers[i].curr_chunk_num - 1;

        // we are restarting from saved state after a crash so we need to restore
        const auto &chunk_folder =
            writers[i].getChunkFolderPath(config.write_folder, restart_chunk_num);

        auto *checkpoint_indices =
            writers[i].restoreCheckPointIndices(chunk_folder, restart_chunk_num);

        // get the checkpointed read_indices from the writer threads and then do
        for (int j = 0; j < num_disc_buckets; ++j) {
            // check file num first
            if (checkpoint_indices[j].file_num < read_indices[j].file_num) {
                // replace both file num and index
                read_indices[j].file_num = checkpoint_indices[j].file_num;
                read_indices[j].file_index = checkpoint_indices[j].file_index;
            } else if (checkpoint_indices[j].file_num == read_indices[j].file_num) {
                // only replace index
                read_indices[j].file_index = checkpoint_indices[j].file_index;
            }
            // if file num is larger then ignore
        }

        const auto links_path = chunk_folder + "/" + IndexChunkWriter::links_filename;

        FILE *f = fopen(links_path.cstr(), "rb");
        if (!f) {
            throw std::runtime_error(("Failed to open links file: " + links_path).cstr());
        }

        // this should not throw since we already checked it buti just include it for sanity check
        // anyway

        uint32_t magic = 0;
        uint32_t last_chunk_num_links = 0;
        if (fread(&magic, sizeof(uint32_t), 1, f) != 1 ||
            fread(&last_chunk_num_links, sizeof(uint32_t), 1, f) != 1) {
            fclose(f);
            throw std::runtime_error(("Failed to read links header: " + links_path).cstr());
        }
        fclose(f);

        if (magic != IndexChunkWriter::MAGIC_NUM) {
            throw std::runtime_error(("Invalid links magic in: " + links_path).cstr());
        }

        // if last chunk force saved
        if (last_chunk_num_links < config.num_links_per_chunk) {
            writers[i].num_links_prev_run =
                (restart_chunk_num * config.num_links_per_chunk) + last_chunk_num_links;
        } else {
            writers[i].num_links_prev_run =
                (writers[i].curr_chunk_num * config.num_links_per_chunk);
        }

        writers[i].prev_run_chunks_num = writers[i].curr_chunk_num;
    }

    if (restored_any_checkpoint) {
        for (int j = 0; j < num_disc_buckets; ++j) {
            if (read_indices[j].file_num == UINT16_MAX ||
                read_indices[j].file_index == UINT32_MAX) {
                throw std::runtime_error("checkpoint restore left invalid sentinel (UINT16_MAX or "
                                         "UINT32_MAX) in read_indices");
            }
        }
    } else {
        for (int j = 0; j < num_disc_buckets; ++j) {
            read_indices[j].file_num = 0;
            read_indices[j].file_index = 0;
        }
    }
}

const Self::string getBfCheckpointPath(const Self::string &chunk_folder) {
    return chunk_folder + bloom_filename;
}

const Self::string getIndicesPath(const Self::string &chunk_folder) {
    return chunk_folder + read_indices_filename;
}

const Self::string ChunkWriters::getChunkFolderPath(const Self::string &curr_folder,
                                                    uint16_t n) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "/%u", n);
    return curr_folder + "/" + tier_name + buf;
}

void CheckpointManager::save_chunk_metadata(const Self::string &chunk_folder,
                                            const Self::string tier_name, Bloomfilter &local_bloom,
                                            BucketIndexNums *local_indices) {
    SPDLOG_INFO("[checkpoint_manager] saving tier [{}] bloom_filter and checkpoint indices for {}",
                tier_name.cstr(), chunk_folder.cstr());

    // save the current bloom filter
    local_bloom.write(chunk_folder + bloom_filename);

    // save the checkpoint indices
    const auto indices_path = getIndicesPath(chunk_folder);
    FILE *f = fopen(indices_path.cstr(), "wb");
    if (!f) [[unlikely]] {
        throw std::runtime_error(
            ("Failed to open checkpoint indices file: " + indices_path).cstr());
    }
    if (fwrite(local_indices, sizeof(BucketIndexNums), num_disc_buckets, f) != num_disc_buckets)
        [[unlikely]] {
        fclose(f);
        throw std::runtime_error(("Failed to write checkpoint indices to: " + indices_path).cstr());
    }
    fclose(f);
}

void ChunkWriters::restoreBloomFilter(const Self::string &chunk_folder) {
    // assert that the metadata folder exists and is a directory
    assert(std::filesystem::exists(chunk_folder.cstr()) &&
           std::filesystem::is_directory(chunk_folder.cstr()));

    // read from the bloom filter file
    const auto bloom_path = getBfCheckpointPath(chunk_folder);

    // assert that the bloom filter file exists
    SPDLOG_INFO("[checkpoint manager] chunk writer for tier {} is restoring it's bloom filter "
                "at filepath: {} ",
                tier_name.cstr(), bloom_path.cstr());

    assert(std::filesystem::exists(bloom_path.cstr()));

    // set the curr_bloom to be the bloom filter file data
    if (!curr_bloom.load(bloom_path)) {
        throw std::runtime_error(("Failed to load bloom filter from: " + bloom_path).cstr());
    }
}

BucketIndexNums *ChunkWriters::restoreCheckPointIndices(const Self::string &chunk_folder,
                                                        uint16_t chunk_num) {
    // assert that the metadata folder exists and is a directory
    assert(std::filesystem::exists(chunk_folder.cstr()) &&
           std::filesystem::is_directory(chunk_folder.cstr()));

    const auto indices_path = getIndicesPath(chunk_folder);

    SPDLOG_INFO(
        "[checkpoint manager] chunk writer for tier {} is restoring it's checkpoint indices for "
        "chunk {} at filepath: {}",
        tier_name.cstr(), chunk_num, indices_path.cstr());

    // assert that the checkpoint indices file exists
    assert(std::filesystem::exists(indices_path.cstr()));

    FILE *f = fopen(indices_path.cstr(), "rb");
    if (!f) {
        throw std::runtime_error(
            ("Failed to open checkpoint indices file: " + indices_path).cstr());
    }
    if (fread(checkpoint_indices, sizeof(BucketIndexNums), num_disc_buckets, f) !=
        num_disc_buckets) {
        fclose(f);
        throw std::runtime_error(
            ("Failed to read checkpoint indices from: " + indices_path).cstr());
    }
    fclose(f);
    return checkpoint_indices;
}

void ChunkWriters::reset(const IndexConfig &config) {
    index = IndexChunkWriter(config.num_links_per_chunk);
    curr_bloom = Bloomfilter(config.bloom_size, bloom_filter_fp_rate);
    curr_chunk_num++;
    num_links_in_chunk = 0;
}

void CheckpointManager::forceSave(double threshold) {
    assert(threshold >= 0 && threshold <= 1.0);
    SPDLOG_INFO("[checkpoint_manager] force saving {} tiers",
                static_cast<int>(LinkTierList::Valid_Count));
    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        if (num_chunks_written.load() >= config.num_chunks) {
            return;
        }
        auto &writer = writers[i];
        if (writer.num_links_in_chunk < threshold * config.num_links_per_chunk) {
            continue;
        }
        const auto chunk_num = writer.curr_chunk_num;
        const auto chunk_folder = writer.getChunkFolderPath(config.write_folder, chunk_num);
        checkAndCreateFolder(chunk_folder);
        SPDLOG_INFO("[checkpoint manager is force saving now...");
        save_chunk_metadata(chunk_folder, writer.tier_name, writer.curr_bloom,
                            writer.checkpoint_indices);
        writer.index.write(chunk_folder);
        writer.curr_chunk_num++;
        writer.was_force_saved = true;
        force_saved = true;
        num_chunks_written++;
        SPDLOG_INFO("[checkpoint_manager] tier [{}] chunk {} force saved", tier_folders[i].cstr(),
                    chunk_num);
    }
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

        const uint32_t full_chunks_this_run =
            writer.curr_chunk_num - writer.prev_run_chunks_num - (writer.was_force_saved ? 1u : 0u);

        // buffered = links in the partial chunk (or current in-memory
        // buffer if not force saved)
        const uint32_t buffered = writer.was_force_saved ? writer.num_links_in_chunk : 0;

        const uint32_t tier_this_run = full_chunks_this_run * config.num_links_per_chunk + buffered;

        const uint32_t tier_all_time = writer.num_links_prev_run + tier_this_run;

        total_links_this_run += tier_this_run;
        total_links_all_time += tier_all_time;

        SPDLOG_INFO(
            "  [{}] chunks flushed: {:>3} (total){}  buffered: {:>6}  "
            "   total_links_this_run: {:>8} (this run)     total_links_in_tier: {:>8} (all time)",
            tier_folders[i].cstr(), writer.curr_chunk_num,
            writer.was_force_saved ? " (last partial)" : "               ", buffered, tier_this_run,
            tier_all_time);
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

/**
first pass

S_tier/ chunkwriter0 {mutex }
    0/
        links.dat
        bloom.dat
        ...
    1/
        bloom1
        ...


    3/
A_tier/ chunkwriter1
    0/
        links.dat
        bloom.dat
        ...
    1/
        bloom1
        ...

crawler has already deduplicated everything
we're pulling from a unique


CRASH

bloom1 + bloom2 +.. = combined bloom

every thread that comes after will start from a base bloom and then they keep hashing


original method:
- thread pool of writer threads
- chunkwriter per tier
    - thread will go to the chunk that it needs to write
    - chunk writer is full it will call a thread over to write it out
    - writer acquire lock for tier
    - writer thread will move and reinitialize a new one
    - release lock for tier
    - write out


new method:
- 8 threads (1 per bucket)
- chunkwriter per tier
- the threads will read and push into a correct chunk writer
- when the chunk writer is full that thread will write it out (making sure to acquire and release
the lock)
- write out

- work steal?


threads need to pull from a single queue and can go to any tier right
- thread pulls from queue
-
- base bloom
-

5 chunk writers for A tier, 4 for B

t0 -> S_tier
use chunkwriter0 to write

1) bloom filter ->
2) how many threads per tier ->

first pass - bloom filter is empty

bloom0 and bloom1 -> combinedbloom

thread0
*/