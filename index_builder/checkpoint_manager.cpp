#include "checkpoint_manager.h"
#include "config.h"
#include "types.h"
#include <cstdint>
#include <filesystem>
#include <stdexcept>

CheckpointManager::CheckpointManager(const Self::string &folder, const Config &cfg)
    : writers(), aggregate({}, {static_cast<uint32_t>(cfg.total_num_links), bloom_filter_fp_rate}),
      stats({}, 0), folder(folder), config(cfg) {

    auto initTier = [&](const Self::string &tier_name, ChunkWriters &writer) {
        Self::string tier_path = folder + "/" + tier_name;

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
            // add to aggregate bloom filter since valid
            aggregate.main_bloom.combine(Bloomfilter(chunk_path + "/" + bloom_name));
        }

        for (const auto &path : to_delete) {
            std::filesystem::remove_all(path.cstr());
        }

        if (chunk_nums.empty()) {
            return;
        }

        writer.prev_run_chunk_num = chunk_nums.size() - 1;
        writer.curr_chunk_num = chunk_nums.size();
    };

    writers.reserve(static_cast<int>(LinkTierList::Valid_Count));
    for (int i = 0; i < static_cast<int>(LinkTierList::Valid_Count); ++i) {
        writers.emplaceBack(folder, cfg.num_links_per_chunk, cfg.total_num_links,
                            bloom_filter_fp_rate);
        initTier(tier_folders[i], writers.back());
    }
}

WorkerAction CheckpointManager::addParsedPage(HtmlParser &&parser, DiscoveredLink &&link_data) {}

void CheckpointManager::forceSave() {}

void CheckpointManager::printStats() {}

void CheckpointManager::saveCheckpoint() {}