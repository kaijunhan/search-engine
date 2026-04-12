#pragma once

#include "StringLib.h"
#include "types.h"
#include <cstdint>
#include <spdlog/spdlog.h>
#include <sys/stat.h>

constexpr auto num_ipc_threads = 1;
constexpr int num_epoll_threads = 24;
constexpr int max_in_flight_epoll = 1024; // 1GB per epoll max
constexpr auto num_disc_buckets = 8;      // we want more parallelism with reading for indexer
constexpr uint32_t num_worker_threads = 5;
constexpr uint32_t num_ipc_worker_threads = 2;
constexpr uint8_t max_seed_dist_depth = MAX_DIST_ALLOWED;
constexpr uint32_t num_selection_queues = 512;
constexpr std::size_t num_per_batch = 16384;
constexpr std::size_t num_remote_per_batch = 2048;
constexpr double bloom_filter_fp_rate = 0.02;
constexpr int max_refill_retries = 100;
constexpr int retry_delay_ms = 2000;
constexpr auto bloom_filter_checkpoint_amount = 250000; // every 30 mins
constexpr double expected_link_rejection_rate =
    0.8; // if p is rejection rate, total_stored_links = (1-p) * total -> we allocate
         // total_stored_links/(1-p) for blooms
constexpr auto max_selection_queue_size = 2048;
constexpr auto max_remote_selection_queue_size = 2048;
constexpr auto max_pending_robots_queue = 512;
constexpr auto max_links_per_host_per_entry = 512;
constexpr auto min_number_words_in_html = 100; // at least these many words on the page
constexpr auto max_robot_file_len = 64 * 1024;
constexpr auto max_result_queue_size = 4096; // handle initial burst better

struct Config {
    const int machine_id;
    const int total_num_machines;
    const uint32_t total_num_links;
    const uint32_t bloom_filter_writeout_num;
    const Self::string working_folder;
    const Self::string frontier_folder;
    const Self::string crawler_folder;
    Self::vector<Self::string> ipc_queues;

    static inline const Self::string frontier_subfolder = "/frontier";
    static inline const Self::string crawler_subfolder = "/crawler";
    static inline const Self::string ipc_subfolder = "/ipc";

    Config(int machine_id, int total_num_machines, uint64_t total_num_links,
           const Self::string &working_folder)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          total_num_links(total_num_links),
          bloom_filter_writeout_num(static_cast<uint32_t>(bloom_filter_checkpoint_amount)),
          working_folder(working_folder), frontier_folder(working_folder + frontier_subfolder),
          crawler_folder(working_folder + crawler_subfolder) {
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
        mkdirIfNeeded(crawler_folder);
        mkdirIfNeeded(working_folder + ipc_subfolder);
        for (auto i = 0; i < num_ipc_worker_threads; ++i) {
            Self::string name = working_folder + ipc_subfolder + "/" + Self::to_string(i);
            mkdirIfNeeded(name);
            ipc_queues.pushBack(std::move(name));
        }
    }

    void print() const {
        SPDLOG_INFO("[config] machine={} total_machines={} total_links={} working_folder={}",
                    machine_id, total_num_machines, total_num_links, working_folder.cstr());
    }
};
