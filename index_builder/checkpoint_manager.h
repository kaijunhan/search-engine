#pragma once

#include "BloomFilter.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "config.h"
#include "helpers.h"
#include "indexer.h"
#include "lock.h"
#include "signals.h"
#include <arpa/inet.h>
#include <cstdint>
#include <dirent.h>
#include <functional>
#include <iostream>
#include <spdlog/spdlog.h>

/**
Owns all shared indexing state, used to checkpoint correctly with index and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg, int num_threads)
        : num_links_crawling(num_threads), num_links_crawled(0), chunk_num(0),
          prev_run_chunk_num(0), main_bloom(cfg.total_num_links, bloom_filter_fp_rate),
          curr_bloom(cfg.total_num_links, bloom_filter_fp_rate), indexer(cfg.num_links_per_chunk),
          folder(folder), config(cfg) {
        // Crash recovery init: find highest contiguous valid (index, bf) pair.
        // both files must exist and have correct magic numbers
        // we delete any files that dont satisfy this
        // also inits main bloom filter as an aggregate of valid chunks
        const auto isValidMagic = [](const char *path, uint32_t expected) -> bool {
            FILE *f = fopen(path, "rb");
            if (!f) {
                return false;
            }
            uint32_t magic = 0;
            fread(&magic, sizeof(uint32_t), 1, f);
            fclose(f);
            return magic == expected;
        };

        for (;; ++chunk_num) {
            const auto index_path = config.getIndexChunkFilepath(chunk_num);
            const auto bf_path = config.getBfCheckpointPath(chunk_num);
            const bool index_exists = fileExists(index_path.cstr());
            const bool bf_exists = fileExists(bf_path.cstr());

            if (!index_exists && !bf_exists) {
                break;
            }
            if (!index_exists) {
                remove(bf_path.cstr());
                break;
            }
            if (!bf_exists) {
                remove(index_path.cstr());
                break;
            }
            // both files exist at this point, we check if both valid
            if (!isValidMagic(index_path.cstr(), IndexChunkWriter::MAGIC_NUM) ||
                !isValidMagic(bf_path.cstr(), Bloomfilter::MAGIC_NUM)) {
                remove(index_path.cstr());
                remove(bf_path.cstr());
                break;
            }

            Bloomfilter chunk_bf(bf_path);
            main_bloom.combine(chunk_bf);
        }

        // delete any additional files if present
        const auto deleteUntrackedFiles =
            [&](const Self::string &folder, uint16_t curr_chunk,
                std::function<std::optional<uint16_t>(const char *)> callback) {
                DIR *dir = opendir(folder.cstr());
                if (!dir) {
                    throw std::runtime_error("No folder present\n");
                }
                struct dirent *entry;
                while ((entry = readdir(dir)) != nullptr) {
                    if (entry->d_type == DT_REG) {
                        auto num = callback(entry->d_name);
                        if (num.has_value() && num.value() < chunk_num) {
                            continue;
                        }
                        auto path = folder + "/" + entry->d_name;
                        remove(path.cstr());
                    }
                }
                closedir(dir);
            };

        deleteUntrackedFiles(config.index_folder, chunk_num, config.getIndexChunkNum);
        deleteUntrackedFiles(config.filter_folder, chunk_num, config.getBfCheckpointNum);
        prev_run_chunk_num = chunk_num;
    }

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(HtmlParser &&parser, DiscoveredLink &&link_data) {
        Self::LockGuard indexer_guard(indexer_mutex);
        {
            Self::LockGuard bloom_guard(bloom_mutex);
            if (main_bloom.contains(link_data.link) || curr_bloom.contains(link_data.link)) {
                SPDLOG_INFO("[checkpoint_manager]: page from [{}] previously indexed, skipping",
                            link_data.link.cstr());
                return WorkerAction::Continue;
            }
            // NOTE: we only insert into bloom_filter here to maintain checkpoint states better,
            // this comes at the cost of occasional duplicates in frontier store
            curr_bloom.insert(link_data.link);
        }
        auto success = indexer.insert(std::move(parser), std::move(link_data));
        if (!success) {
            SPDLOG_ERROR("[checkpoint_manager]: failed to index [{}]", link_data.link.cstr());
            return WorkerAction::Continue;
        }
        num_links_crawling--;
        num_links_crawled++;

        if (num_links_crawled % config.num_links_per_chunk == 0) {
            Self::LockGuard bloom_guard(bloom_mutex);
            SPDLOG_INFO("!!!!! Saving chunk: {}...", chunk_num);
            saveCheckpoint(config); // TODO: consider using 2 separate instances -> allow 1 to write
                                    // and 1 to continue
            SPDLOG_INFO("!!!!! Successfully saved chunk: {}", chunk_num - 1);
        }

        if (num_links_crawled + num_links_crawling >= config.total_num_links) {
            if (num_links_crawling == 0) {
                return WorkerAction::ExitAndSignalDone;
            }
            return WorkerAction::Exit;
        }
        num_links_crawling++;
        return WorkerAction::Continue;
    }

    void forceSave() {
        Self::LockGuard indexer_guard(indexer_mutex);
        Self::LockGuard bloom_guard(bloom_mutex);
        saveCheckpoint(config);
    }

    void printStats() {
        SPDLOG_INFO("[stats] links_crawled={} chunks_written={} highest_chunk_number={} "
                    "intended_total_links={} progress={}%",
                    num_links_crawled, chunk_num - prev_run_chunk_num, chunk_num - 1,
                    config.total_num_links, (num_links_crawled * 100 / config.total_num_links));
    }

  private:
    Self::Mutex indexer_mutex;
    Self::Mutex bloom_mutex;

    uint64_t num_links_crawling;
    uint64_t num_links_crawled;
    uint16_t chunk_num;
    uint16_t prev_run_chunk_num;

    Bloomfilter main_bloom; // accumulates all seen links (except current chunk)
    Bloomfilter curr_bloom; // accumulates links since last checkpoint
    IndexChunkWriter indexer;
    const Self::string folder;
    const Config &config;

    void saveCheckpoint(const Config &config) {
        indexer.write(config.getIndexChunkFilepath(chunk_num));
        curr_bloom.write(config.getBfCheckpointPath(chunk_num));
        main_bloom.combine(curr_bloom);
        curr_bloom.clear();
        chunk_num++;
    }
};