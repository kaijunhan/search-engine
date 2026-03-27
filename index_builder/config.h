#pragma once

#include "StringLib.h"
#include <cstdint>
#include <optional>
#include <spdlog/spdlog.h>
#include <sys/stat.h>

constexpr uint64_t num_crawler_threads = 16;
constexpr uint8_t max_seed_dist_depth = 255; // TODO: adjust to a better seed dist
constexpr uint32_t num_queues = 128;
constexpr std::size_t num_per_batch = 2048;
constexpr double bloom_filter_fp_rate = 0.025;
constexpr int max_refill_retries = 3;
constexpr int retry_delay_ms = 5000;

struct Config {
    const int machine_id;
    const int total_num_machines;
    const uint64_t total_num_links;
    const uint32_t num_links_per_chunk;
    const uint16_t num_chunks;
    const Self::string working_folder;
    const Self::string index_folder;
    const Self::string filter_folder;
    inline static const Self::string index_subfolder = "index";
    inline static const Self::string bloom_filter_subfolder = "filter";

    Config(int machine_id, int total_num_machines, uint64_t total_num_links,
           uint32_t num_links_per_chunk, uint16_t num_chunks, const Self::string &working_folder)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          total_num_links(total_num_links), num_links_per_chunk(num_links_per_chunk),
          num_chunks(num_chunks), working_folder(working_folder),
          index_folder(working_folder + "/" + index_subfolder),
          filter_folder(working_folder + "/" + bloom_filter_subfolder) {
        struct stat st;
        if (stat(this->working_folder.cstr(), &st) != 0 || !S_ISDIR(st.st_mode)) {
            throw std::runtime_error(
                ("Working folder does not exist: " + this->working_folder).cstr());
        }
        const auto ensureDirExists = [](const Self::string &path) {
            struct stat st;
            if (stat(path.cstr(), &st) != 0) {
                if (mkdir(path.cstr(), 0755) != 0) {
                    throw std::runtime_error(("Failed to create folder: " + path).cstr());
                }
            } else if (!S_ISDIR(st.st_mode)) {
                throw std::runtime_error(("Path exists but is not a directory: " + path).cstr());
            }
        };

        ensureDirExists(index_folder);
        ensureDirExists(filter_folder);
    }

    void print() const {
        SPDLOG_INFO("[config] machine={} total_machines={} total_links={} links_per_chunk={} "
                    "chunks={} working_folder={} index_folder={} filter_folder={}",
                    machine_id, total_num_machines, total_num_links, num_links_per_chunk,
                    num_chunks, working_folder.cstr(), index_folder.cstr(), filter_folder.cstr());
    }

    Self::string getIndexChunkFilepath(uint16_t n) const {
        char buf[8];
        snprintf(buf, sizeof(buf), "%03u", n);
        return index_folder + "/index_chunk" + buf + ".dat";
    }

    Self::string getBfCheckpointPath(uint16_t n) const {
        char buf[8];
        snprintf(buf, sizeof(buf), "%03u", n);
        return filter_folder + "/bf_chunk" + buf + ".dat";
    }

    static std::optional<uint16_t> getIndexChunkNum(const char *filename) {
        unsigned n;
        if (sscanf(filename, "index_chunk%u.dat", &n) == 1)
            return static_cast<uint16_t>(n);
        return std::nullopt;
    }

    static std::optional<uint16_t> getBfCheckpointNum(const char *filename) {
        unsigned n;
        if (sscanf(filename, "bf_chunk%u.dat", &n) == 1)
            return static_cast<uint16_t>(n);
        return std::nullopt;
    }
};
