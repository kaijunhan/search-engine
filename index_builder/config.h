#pragma once

#include "StringLib.h"
#include <cstdint>
#include <spdlog/spdlog.h>
#include <sys/stat.h>

constexpr uint32_t num_worker_threads = 16;
constexpr uint8_t max_seed_dist_depth = 255; // TODO: adjust to a better seed dist
constexpr uint32_t num_selection_queues = 256;
constexpr std::size_t num_per_batch = 8192;
constexpr double bloom_filter_fp_rate = 0.025;
constexpr double force_save_percentage = 0.50;
constexpr int max_refill_retries = 3;
constexpr int retry_delay_ms = 5000;

struct Config {
    const int machine_id;
    const int total_num_machines;
    const uint32_t total_num_links;
    const uint32_t num_links_per_chunk;
    const uint16_t num_chunks;
    const Self::string working_folder;
    const Self::string frontier_folder;
    const Self::string index_folder;

    static inline const Self::string frontier_subfolder = "/frontier";
    static inline const Self::string index_subfolder = "/index";

    Config(int machine_id, int total_num_machines, uint64_t total_num_links,
           uint32_t num_links_per_chunk, uint16_t num_chunks, const Self::string &working_folder)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          total_num_links(total_num_links), num_links_per_chunk(num_links_per_chunk),
          num_chunks(num_chunks), working_folder(working_folder),
          frontier_folder(working_folder + frontier_subfolder),
          index_folder(working_folder + index_subfolder) {
        struct stat st;
        if (stat(this->working_folder.cstr(), &st) != 0 || !S_ISDIR(st.st_mode)) {
            throw std::runtime_error(
                ("Working folder does not exist: " + this->working_folder).cstr());
        }
        auto mkdirIfNeeded = [](const Self::string &path) {
            struct stat st;
            if (stat(path.cstr(), &st) != 0) {
                if (mkdir(path.cstr(), 0755) != 0) {
                    throw std::runtime_error(("Failed to create folder: " + path).cstr());
                }
            } else if (!S_ISDIR(st.st_mode)) {
                throw std::runtime_error(("Path exists but is not a folder: " + path).cstr());
            }
        };
        mkdirIfNeeded(frontier_folder);
        mkdirIfNeeded(index_folder);
    }

    void print() const {
        SPDLOG_INFO("[config] machine={} total_machines={} total_links={} links_per_chunk={} "
                    "chunks={} working_folder={}",
                    machine_id, total_num_machines, total_num_links, num_links_per_chunk,
                    num_chunks, working_folder.cstr());
    }
};
