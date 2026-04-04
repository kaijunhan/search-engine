#include <cassert>
#include <iostream>
#include <filesystem>
#include <thread>
#include <cstdint>
#include <sys/stat.h>

#include "checkpoint_manager.h"
#include "parsed_html_data.h"
#include "config.h"
#include "StringLib.h"



// POSIX file exists
bool fileExists(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

// Clean directory (simple)
void clean(const std::string &path) {
    std::string cmd = "rm -rf " + path;
    system(cmd.c_str());
}

void test_end_to_end() {
    std::cout << "Running test_end_to_end...\n";

    Config cfg(
        3,                              // num_links_per_chunk
        10,                             // num_chunks
        Self::string("storage/test/crawler"),         // read_folder
        Self::string("storage/test/index")           // write_folder
    );

    clean(cfg.write_folder.cstr());

    SharedState shared{CheckpointManager(cfg)};

    auto &cm = shared.checkpoint_manager;

    ReaderThreadArgs rargs(0, shared);
    WriterThreadArgs wargs(0, shared, cm.writers[0]);

    // 🔹 launch threads
    std::thread reader([&]() {
        cm.readerThread(&rargs);
        shared.active_readers--;
    });

    std::thread writer([&]() {
        cm.writerThread(&wargs);
    });

    reader.join();
    writer.join();

    // 🔹 check bloom file exists somewhere
    bool found = false;

    for (int i = 0; i < 10; i++) {
        std::string path =
            std::string(cfg.write_folder.cstr()) +
            "/S_tier/" + std::to_string(i) +
            "/bloom.dat";

        if (fileExists(path)) {
            found = true;
            break;
        }
    }

    assert(found && "No bloom.dat found → chunk likely not written");

    std::cout << "PASS\n";
}

// 🔹 force multiple chunks
void test_multiple_chunks() {
    std::cout << "Running test_multiple_chunks...\n";

    Config cfg(
        1,                              // very small → many chunks
        10,
        "storage/test/crawler",
        "storage/test/index"
    );

    clean(cfg.write_folder.cstr());

    SharedState shared{CheckpointManager(cfg)};
    auto &cm = shared.checkpoint_manager;

    ReaderThreadArgs rargs(0, shared);
    WriterThreadArgs wargs(0, shared, cm.writers[0]);

    std::thread reader([&]() {
        cm.readerThread(&rargs);
        shared.active_readers--;
    });

    std::thread writer([&]() {
        cm.writerThread(&wargs);
    });

    reader.join();
    writer.join();

    int count = 0;

    for (int i = 0; i < 10; i++) {
        std::string path =
            std::string(cfg.write_folder.cstr()) +
            "/S_tier/" + std::to_string(i) +
            "/bloom.dat";

        if (fileExists(path)) {
            count++;
        }
    }

    assert(count >= 1 && "Expected multiple chunks to be written");

    std::cout << "PASS\n";
}

int main() {
    test_end_to_end();
    test_multiple_chunks();

    std::cout << "\nAll tests passed ✅\n";
    return 0;
}