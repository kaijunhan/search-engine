#include <cassert>
#include <iostream>
#include <filesystem>
#include <thread>

#include "checkpoint_manager.h"
#include "parsed_html_data.h"
#include "config.h"

namespace fs = std::filesystem;

// 🔹 Helper: create fake ParsedHTMLDataView
ParsedHTMLDataView makeFakeView(const std::string &url) {
    ParsedHTMLDataView view;

    view.data.link = url;  // must match your type
    view.titleWords = {"hello", "world"};
    view.words = {"test", "data"};
    view.description = {"desc"};
    view.links = {};
    view.base = url;

    return view;
}

// 🔹 Helper: push fake entry into queue
void pushEntry(CheckpointManager &cm, int tid,
               int bucket_id, int read_index,
               const std::string &url) {

    CheckpointManager::readData data;
    data.bucket_id = bucket_id;
    data.read_index = read_index;
    data.data_view = makeFakeView(url);

    cm.tiered_queues[tid].push(data);
}

// 🔹 Helper: check file exists
bool exists(const std::string &path) {
    return fs::exists(path);
}

void test_basic_chunk_flush() {
    std::cout << "Running test_basic_chunk_flush...\n";

    Config cfg;
    cfg.write_folder = "storage/test/index";
    cfg.num_links_per_chunk = 3;

    CheckpointManager cm(cfg);

    int tid = 0;

    // push 3 entries → should trigger flush
    pushEntry(cm, tid, 0, 1, "a.com");
    pushEntry(cm, tid, 0, 2, "b.com");
    pushEntry(cm, tid, 0, 3, "c.com");

    SharedState shared;
    shared.active_readers = 0; // force exit condition
    shared.checkpoint_manager = cm;

    WriterThreadArgs args(tid, shared, cm.writers[tid]);

    // run writer thread directly
    CheckpointManager::writerThread(&args);

    // check output directory exists
    std::string chunk_path = cfg.write_folder + "/S_tier/0";

    assert(exists(chunk_path));
    assert(exists(chunk_path + "/bloom.bin"));
    assert(exists(chunk_path + "/checkpoint.bin"));

    std::cout << "PASS\n";
}

void test_bloom_dedup() {
    std::cout << "Running test_bloom_dedup...\n";

    Config cfg;
    cfg.write_folder = "storage/test/index";
    cfg.num_links_per_chunk = 10;

    CheckpointManager cm(cfg);
    int tid = 0;

    // push duplicates
    pushEntry(cm, tid, 0, 1, "dup.com");
    pushEntry(cm, tid, 0, 2, "dup.com");
    pushEntry(cm, tid, 0, 3, "dup.com");

    SharedState shared;
    shared.active_readers = 0;
    shared.checkpoint_manager = cm;

    WriterThreadArgs args(tid, shared, cm.writers[tid]);

    CheckpointManager::writerThread(&args);

    // if dedup worked, only 1 link should be indexed
    assert(cm.writers[tid].num_links_in_chunk <= 1);

    std::cout << "PASS\n";
}

void test_checkpoint_indices() {
    std::cout << "Running test_checkpoint_indices...\n";

    Config cfg;
    cfg.write_folder = "storage/test/index";
    cfg.num_links_per_chunk = 10;

    CheckpointManager cm(cfg);
    int tid = 0;

    pushEntry(cm, tid, 2, 42, "x.com");

    SharedState shared;
    shared.active_readers = 0;
    shared.checkpoint_manager = cm;

    WriterThreadArgs args(tid, shared, cm.writers[tid]);

    CheckpointManager::writerThread(&args);

    assert(args.checkpoint_indices[2].index == 42);

    std::cout << "PASS\n";
}

int main() {
    fs::remove_all("storage/test/index"); // clean before tests

    test_basic_chunk_flush();
    test_bloom_dedup();
    test_checkpoint_indices();

    std::cout << "\nAll tests passed ✅\n";
    return 0;
}