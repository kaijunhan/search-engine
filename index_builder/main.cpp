#include "index_config.h"
#include "index_threads.h"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <iostream>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <string>

using namespace std;
using namespace Self;

// ./index -r "../storage/test/crawler" -w "../storage/test" -n 2 -c 15

/**
 * REQUIRES: read folder path and write folder path are specified and these folder paths do not have
 * trailing
 * EFFECTS: builds the index and writes it out onto disk
 * RETURNS: exit code 0 for success
 */

int main(int argc, char *argv[]) {
    auto start = std::chrono::steady_clock::now();
    std::srand(std::time(0));

    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("r,read", "Read folder storing documents", cxxopts::value<std::string>())
        ("w,write", "Write folder to store index chunks", cxxopts::value<std::string>())
        ("n,number", "Number of links per index chunk", cxxopts::value<uint32_t>())
        ("c,chunks", "Number of index chunks to make", cxxopts::value<uint16_t>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }

    const auto read_folder = result["read"].as<std::string>();
    const auto write_arg = result["write"].as<std::string>();

    // assert that the read and write folders do not have trailing '/'
    assert(!read_folder.empty() && read_folder.back() != '/');
    assert(!write_arg.empty() && write_arg.back() != '/');

    const auto write_folder = write_arg + index_subfolder;
    const auto num_links_per_chunk = result["number"].as<uint32_t>();
    const auto num_chunks = result["chunks"].as<uint16_t>();

    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);

    // check read folder
    if (!std::filesystem::is_directory(read_folder)) {
        throw std::runtime_error("[main] Read folder does not exist: " + read_folder);
    }

    // check write folder
    if (!std::filesystem::is_directory(write_folder)) {
        if (mkdir(write_folder.c_str(), 0755) != 0) {
            throw std::runtime_error(
                ("Failed to create index subfolder folder: " + write_folder).c_str());
        }
    }

    // Handle rare case when we want a small index to test, we might create too many otherwise
    auto cfg = IndexConfig(num_links_per_chunk, num_chunks, read_folder, write_folder);

    SharedState state = {.checkpoint_manager = CheckpointManager(cfg),
                         .active_threads = {num_index_threads}};

    // Make indexer threads
    SPDLOG_INFO("[main] spawning {} indexer threads", num_index_threads);
    pthread_t index_threads[num_index_threads];
    for (int i = 0; i < num_index_threads; ++i) {
        auto *args = new ThreadArgs(i, state);
        pthread_create(index_threads + i, NULL, CheckpointManager::indexThread, args);
    }

    /**
     * main loop spawns writer threads and waits for them to finish -> only join writers when all
     * readers done (atomic int hits zero) and this writer has nothing to pull from its queue -
     * atomic<int> for writers
     */
    SPDLOG_INFO("[main] all threads spawned, entering wait loop");

    uint8_t num_active = state.active_threads.load();
    while (num_active > 0) {
        state.active_threads.wait(num_active); // atomically checks num_active before going to sleep
        num_active = state.active_threads.load();
    }

    //////// graceful shutdown /////////

    // Shutdown reader and writer threads
    assert(state.active_threads == 0);

    for (int i = 0; i < num_index_threads; ++i) {
        pthread_join(index_threads[i], NULL);
        SPDLOG_INFO("[main] index thread {} joined", i);
    }

    // // save whatever extra work has been done so far
    state.checkpoint_manager.forceSave(force_save_percentage);

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();

    SPDLOG_INFO("[main] done, took: {}s", elapsed / 1000.0);
    state.checkpoint_manager.printStats();

    return 0;
}

/**
read_folder
    num buckets x folders
        file1
        file2 - represents a collection of n pages
        file3
        ...

write_folder
    S_tier/
        - metadata
            - bloom0x.dat
            - read_indices0x.dat
            - bloom0x+1.dat
            -read_indices0x+1.dat
        0/
            - anchor_text.dat
            - dict.dat
            - links.dat
        1/
        2/
        3/
    A_tier/

data.getTier();
reader thread - reading from a bucket - this is a mix of tiers - sending a parsedHtmlDataView
8 readers -> send to respective tier queue -> 5 writers
                ^ go to correct tier

[S] <- ParsedHtmlDataView Object?
[A] <-
[B]
[C]
[D]

mmap is thread-safe but theres races

checkpoint manager is receiving this view
you will have to send the link to its appropriate tier -
writer thread
 */
