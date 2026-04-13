#include "checkpoint_manager.h"
#include "BloomFilter.h"
#include "Common.h"
#include "config.h"
#include "disk_queue.h"
#include "disk_queue_viewer.h"
#include "link_data.h"
#include "lock.h"
#include "parsed_html_data.h"
#include "types.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <stdexcept>

static std::optional<uint16_t> getBfCheckpointNum(const char *filename) {
    if (strncmp(filename, "bloom", 5) != 0)
        return std::nullopt;
    const char *num_start = filename + 5;
    char *end = nullptr;
    long n = strtol(num_start, &end, 10);
    if (end == num_start || strcmp(end, ".dat") != 0)
        return std::nullopt;
    if (n < 0 || n > UINT16_MAX)
        return std::nullopt;
    return static_cast<uint16_t>(n);
}

static std::optional<uint16_t> getChunkNum(const char *filename) {
    if (strncmp(filename, "chunk_", 6) != 0)
        return std::nullopt;
    const char *num_start = filename + 6;
    char *end = nullptr;
    long n = strtol(num_start, &end, 10);
    if (end == num_start || strcmp(end, ".dat") != 0)
        return std::nullopt;
    if (n < 0 || n > UINT16_MAX)
        return std::nullopt;
    return static_cast<uint16_t>(n);
}

BucketWriters::BucketWriters(const Self::string &bloom_folder, const Self::string &writer_folder,
                             int num_bloom_obj)
    : mutex(), disk_writer(writer_folder), bloom(num_bloom_obj, bloom_filter_fp_rate),
      latest_bf_checkpoint_num(0), num_links_crawled(0), writer_folder(writer_folder),
      bloom_folder(bloom_folder) {

    struct stat st{};
    if (stat(writer_folder.cstr(), &st) != 0) {
        mkdir(writer_folder.cstr(), 0755);
    }
    if (stat(bloom_folder.cstr(), &st) != 0) {
        mkdir(bloom_folder.cstr(), 0755);
        return; // fresh start
    }

    Self::vector<Self::string> bf_paths;
    Self::vector<Self::string> chunk_paths;

    // scan bloom folder for checkpoints
    DIR *dir = opendir(bloom_folder.cstr());
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (getBfCheckpointNum(entry->d_name).has_value()) {
                bf_paths.pushBack(bloom_folder + "/" + entry->d_name);
            }
        }
        closedir(dir);
    }

    // scan writer folder for chunk files
    dir = opendir(writer_folder.cstr());
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (getChunkNum(entry->d_name).has_value()) {
                chunk_paths.pushBack(writer_folder + "/" + entry->d_name);
            }
        }
        closedir(dir);
    }

    std::sort(bf_paths.begin(), bf_paths.end());
    std::sort(chunk_paths.begin(), chunk_paths.end());

    Self::vector<Self::string> to_del;

    const auto checkBloom = [&](const Self::string &path) -> bool {
        int fd = open(path.cstr(), O_RDONLY);
        if (fd < 0) {
            return false;
        }
        uint32_t magic = 0;

        bool valid =
            (read(fd, &magic, sizeof(magic)) == sizeof(magic)) && (magic == Bloomfilter::MAGIC_NUM);
        ::close(fd);
        return valid;
    };

    while (!bf_paths.empty() && !checkBloom(bf_paths.back())) {
        SPDLOG_INFO("[BucketWriters] discarding corrupt bloom checkpoint: {}", bf_paths.back().cstr());
        to_del.pushBack(bf_paths.back());
        bf_paths.popBack();
    }

    if (!bf_paths.empty()) {
        // load the latest valid one
        bloom.load(bf_paths.back());
        const char *full = bf_paths.back().cstr();
        const char *filename = strrchr(full, '/');
        filename = filename ? filename + 1 : full;
        latest_bf_checkpoint_num = getBfCheckpointNum(filename).value();
        SPDLOG_INFO("[BucketWriters] loaded bloom checkpoint {} with {} entries",
                    bf_paths.back().cstr(), bloom.count());
    } else {
        SPDLOG_INFO("[BucketWriters] no valid bloom checkpoint found, starting with empty filter");
    }

    const auto num_entries = bloom.count();
    uint32_t total_chunk_entries = 0;

    const auto deleteWriterFolder = [&]() {
        std::error_code ec;
        std::filesystem::remove_all(writer_folder.cstr(), ec);
        if (ec) {
            throw std::runtime_error(("Failed to wipe writer folder: " + writer_folder).cstr());
        }
        std::filesystem::create_directories(writer_folder.cstr(), ec);
        if (ec) {
            throw std::runtime_error(("Failed to recreate writer folder: " + writer_folder).cstr());
        }
        bloom = Bloomfilter(num_bloom_obj, bloom_filter_fp_rate);
        latest_bf_checkpoint_num = 0;
        SPDLOG_WARN("[BucketWriters] wiped writer folder {}", writer_folder.cstr());
    };

    const auto deleteChunksIfExceedsThreshold = [&](const Self::string &chunk) {
        if (total_chunk_entries < num_entries / 2) {
            deleteWriterFolder();
            to_del.clear();
        } else {
            for (auto &rest : chunk_paths) {
                if (rest >= chunk) {
                    to_del.pushBack(rest);
                }
            }
        }
    };

    for (int i = 0; i < (int)chunk_paths.size(); ++i) {
        auto &path = chunk_paths[i];
        int fd = open(path.cstr(), O_RDONLY);
        if (fd < 0) {
            deleteChunksIfExceedsThreshold(path);
            chunk_paths.resize(i);
            break;
        }

        using DQ = DiskQueue<ParsedHTMLData, uint32_t>;
        alignas(SingleChunkMetadata) char meta_buf[sizeof(SingleChunkMetadata)];
        bool valid = false;
        uint32_t chunk_pushes = 0;

        if (read(fd, meta_buf, sizeof(meta_buf)) == sizeof(meta_buf)) {
            uint32_t magic = 0;
            std::memcpy(&magic, meta_buf, sizeof(magic));
            if (magic == DQ::MAGIC_NUM) {
                valid = true;
                AtomicPair data(0, 0);
                std::memcpy(&data, meta_buf + offsetof(SingleChunkMetadata, data), sizeof(data));
                chunk_pushes = data.second();
                total_chunk_entries += chunk_pushes;
            }
        }
        ::close(fd);

        if (!valid) {
            SPDLOG_INFO("[BucketWriters] corrupt chunk at {}, truncating from here", path.cstr());
            deleteChunksIfExceedsThreshold(path);
            chunk_paths.resize(i);
            break;
        }

        if (total_chunk_entries > num_entries) {
            uint32_t already_seen = chunk_pushes - (total_chunk_entries - num_entries);
            SPDLOG_INFO("[BucketWriters] replaying {} unseen entries from chunk {} onward into bloom",
                        total_chunk_entries - num_entries, path.cstr());
            DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(path);
            viewer.adv(already_seen);
            while (!viewer.done()) {
                auto entry = viewer.getNext();
                if (!entry.has_value()) {
                    break;
                }
                bloom.insert(entry->data.getLink());
            }

            for (int j = i + 1; j < (int)chunk_paths.size(); ++j) {
                DiskQueueViewer<ParsedHTMLDataView, uint32_t> v(chunk_paths[j]);
                while (!v.done()) {
                    auto entry = v.getNext();
                    if (!entry.has_value()) {
                        break;
                    }
                    bloom.insert(entry->data.getLink());
                }
            }
            break;
        }
    }

    if (!to_del.empty()) {
        SPDLOG_INFO("[BucketWriters] cleaning up {} stale files", to_del.size());
    }
    for (auto &path : to_del) {
        remove(path.cstr());
    }
    SPDLOG_INFO("[BucketWriters] recovery complete: bloom_entries={}, chunk_files={}",
                bloom.count(), chunk_paths.size());
}

Self::string BucketWriters::getBfCheckpointPath(uint16_t n) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "/bloom%06u.dat", n);
    return bloom_folder + buf;
}

Self::string BucketWriters::getChunkPath(uint16_t n) const {
    char buf[32];
    snprintf(buf, sizeof(buf), "/chunk_%07u.dat", n);
    return writer_folder + buf;
}

void BucketWriters::writeBloomSnapshot() {
    uint16_t next = latest_bf_checkpoint_num + 1;
    Self::string path = getBfCheckpointPath(next);
    bloom.write(path);
    if (latest_bf_checkpoint_num > 0) {
        remove(getBfCheckpointPath(latest_bf_checkpoint_num).cstr());
    }
    latest_bf_checkpoint_num = next;
}

CheckpointManager::CheckpointManager(const Self::string &folder, const Config &cfg)
    : num_links_crawled(0), config(cfg) {
    for (int i = 0; i < num_disc_buckets; ++i) {
        Self::string bucket_folder = cfg.crawler_folder + "/bucket_" + Self::to_string(i);
        struct stat st;
        if (stat(bucket_folder.cstr(), &st) != 0) {
            mkdir(bucket_folder.cstr(), 0755);
        }
        Self::string pages_folder = bucket_folder + "/pages";
        if (stat(pages_folder.cstr(), &st) != 0) {
            mkdir(pages_folder.cstr(), 0755);
        }
        disk_writers[i] = Self::UniquePtr<BucketWriters>::make(
            bucket_folder, pages_folder,
            (static_cast<double>(cfg.total_num_links) * 2 / num_disc_buckets) /
                (1 - expected_link_rejection_rate));
        auto &writer = *disk_writers[i];
        writer.num_links_crawled = writer.bloom.count();
        num_links_crawled.fetch_add(writer.num_links_crawled, std::memory_order_relaxed);
    }
    SPDLOG_INFO("[CheckpointManager] restored num_links_crawled={}", num_links_crawled.load());
}

WorkerAction CheckpointManager::addParsedPage(HtmlParser &&parser, StoredLink &&discovered_link, uint32_t gzip_size) {
    if (num_links_crawled.load(std::memory_order_acquire) >= config.total_num_links) {
        return WorkerAction::Exit; // no need to signal here
    }

    const auto num_words = parser.words.size() + parser.titleWords.size();
    if (num_words < min_number_words_in_html) {
        return WorkerAction::Continue;
    }

    // we have bucket index by min_shingles -> easier to keep track on indexing side later on
    const auto index = parser.min_shingles_hash % num_disc_buckets;

    ParsedHTMLData disk_output = {
        .data = std::move(discovered_link),
        .parsed_html_owned = std::move(parser),
        .gzip_size = gzip_size
    };

    auto &writer = *disk_writers[index];
    Self::LockGuard guard(writer.mutex);
    if (writer.bloom.contains(disk_output.data.link)) {
        return WorkerAction::Continue;
    }

    writer.bloom.insert(disk_output.data.link);
    writer.disk_writer.push(disk_output);

    auto total = num_links_crawled.fetch_add(1, std::memory_order_release) + 1;
    if (total >= config.total_num_links) {
        return WorkerAction::ExitAndSignal;
    }
    writer.num_links_crawled++;
    if (writer.num_links_crawled % 1000 == 0) {
        SPDLOG_INFO("[CheckpointManager] bucket {} parsed {} of {} total links parsed", index,
                    writer.num_links_crawled, num_links_crawled.load(std::memory_order_relaxed));
    }
    if (writer.num_links_crawled % config.bloom_filter_writeout_num == 0) {
        SPDLOG_INFO("[CheckpointManager] bucket {}: writing bloom filter", index);
        writer.writeBloomSnapshot();
    }
    return WorkerAction::Continue;
}

void CheckpointManager::save() {
    for (int i = 0; i < num_disc_buckets; ++i) {
        disk_writers[i]->writeBloomSnapshot();
    }
}

void CheckpointManager::printStats() {
    SPDLOG_INFO("[checkpoint_manager] total crawled: {}", num_links_crawled.load());
    for (int i = 0; i < num_disc_buckets; ++i) {
        auto &writer = *disk_writers[i];
        Self::LockGuard guard(writer.mutex);
        SPDLOG_INFO("[checkpoint_manager] bucket {} bloom_count={}", i, writer.bloom.count());
    }
}
