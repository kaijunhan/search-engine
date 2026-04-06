#pragma once

#include "../crawler/config.h"
#include "StringLib.h"
#include "types.h"
#include <cstdint>
#include <spdlog/spdlog.h>
#include <sys/stat.h>

constexpr auto num_index_threads = 1;
constexpr double force_save_percentage =
    0.5;                             // chunk must be at least half full in order to force save
constexpr auto bloom_size = 1280000; // TODO: not fixed constant -> some scalar of num_indexed
constexpr auto bloom_fp_rate = 0.025;
inline const std::string index_subfolder = "/index";

struct IndexConfig {
    const uint32_t num_links_per_chunk;
    const uint16_t num_chunks;
    const Self::string read_folder;
    const Self::string write_folder;

    IndexConfig(uint32_t num_links_per_chunk, uint16_t num_chunks, const Self::string &read_folder,
                const Self::string &write_folder)
        : num_links_per_chunk(num_links_per_chunk), num_chunks(num_chunks),
          read_folder(read_folder), write_folder(write_folder) {
        struct stat st;
        if (stat(this->read_folder.cstr(), &st) != 0 || !S_ISDIR(st.st_mode)) {
            throw std::runtime_error(
                ("Working folder does not exist: " + this->read_folder).cstr());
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
        mkdirIfNeeded(write_folder);
    }

    void print() const {
        SPDLOG_INFO("[config] links_per_chunk={} "
                    "chunks={} read_folder={} write_folder={}",
                    num_links_per_chunk, num_chunks, read_folder.cstr(), write_folder.cstr());
    }
};
