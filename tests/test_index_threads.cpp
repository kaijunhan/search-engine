// #include <cassert>
// #include <iostream>
// #include <filesystem>
// #include <thread>
// #include <cstdint>
// #include <sys/stat.h>

// #include "checkpoint_manager.h"
// #include "parsed_html_data.h"
// #include "config.h"
// #include "StringLib.h"
// #include "index_threads.h"

// // wip it's not compiling

// // POSIX file exists
// bool fileExists(const std::string &path) {
//     struct stat st;
//     return stat(path.c_str(), &st) == 0;
// }

// // Clean directory (simple)
// void clean(const std::string &path) {
//     std::string cmd = "rm -rf " + path;
//     system(cmd.c_str());
// }

// void test_end_to_end() {
//     std::cout << "Running test_end_to_end...\n";

//     IndexConfig cfg(
//         3,         // num_links_per_chunk
//         10,        // num_chunks
//         Self::string("storage/test/crawler"),         // read_folder
//         Self::string("storage/test/index")           // write_folder
//     );

//     clean(cfg.write_folder.cstr());

//     SharedState shared{CheckpointManager(cfg)};

//     auto &cm = shared.checkpoint_manager;

//     ReaderThreadArgs rargs(0, shared);
//     WriterThreadArgs wargs(0, shared);

//     // launch threads
//     std::thread reader([&]() {
//         cm.readerThread(&rargs);
//         shared.active_readers--;
//     });

//     std::thread writer([&]() {
//         cm.writerThread(&wargs);
//     });

//     reader.join();
//     writer.join();

//     // check bloom file exists somewhere
//     bool found = false;

//     for (int i = 0; i < 10; i++) {
//         std::string path =
//             std::string(cfg.write_folder.cstr()) +
//             "/S_tier/" + std::to_string(i) +
//             "/bloom.dat";

//         if (fileExists(path)) {
//             found = true;
//             break;
//         }
//     }

//     assert(found && "No bloom.dat found → chunk likely not written");

//     std::cout << "PASS\n";
// }

// // force multiple chunks
// void test_multiple_chunks() {
//     std::cout << "Running test_multiple_chunks...\n";

//     IndexConfig cfg(
//         1,                              // very small → many chunks
//         10,
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     SharedState shared{CheckpointManager(cfg)};
//     auto &cm = shared.checkpoint_manager;

//     ReaderThreadArgs rargs(0, shared);
//     WriterThreadArgs wargs(0, shared);

//     std::thread reader([&]() {
//         cm.readerThread(&rargs);
//         shared.active_readers--;
//     });

//     std::thread writer([&]() {
//         cm.writerThread(&wargs);
//     });

//     reader.join();
//     writer.join();

//     int count = 0;

//     for (int i = 0; i < 10; i++) {
//         std::string path =
//             std::string(cfg.write_folder.cstr()) +
//             "/S_tier/" + std::to_string(i) +
//             "/bloom.dat";

//         if (fileExists(path)) {
//             count++;
//         }
//     }

//     assert(count >= 1 && "Expected multiple chunks to be written");

//     std::cout << "PASS\n";
// }

// // Test multiple writer threads concurrently
// void test_multiple_writers() {
//     std::cout << "Running test_multiple_writers...\n";

//     IndexConfig cfg(
//         2,                          // num_links_per_chunk
//         5,                          // num_chunks
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     SharedState shared{CheckpointManager(cfg)};
//     auto &cm = shared.checkpoint_manager;

//     const int num_writers = 3;
//     std::vector<std::thread> writer_threads;
//     std::vector<WriterThreadArgs> args;

//     // Create writer thread args
//     for (int i = 0; i < num_writers; i++) {
//         args.emplace_back(i, shared, cm.chunkWriters());
//     }

//     // Launch multiple writer threads
//     for (int i = 0; i < num_writers; i++) {
//         writer_threads.emplace_back([&, i]() {
//             cm.writerThread(&args[i]);
//         });
//     }

//     // Wait for all writers
//     for (auto &t : writer_threads) t.join();

//     // Check that bloom.dat exists in all tiers
//     int written_chunks = 0;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) written_chunks++;
//     }

//     assert(written_chunks >= 1 && "Expected at least one chunk to be written by multiple
//     writers"); std::cout << "PASS\n";
// }

// // Test writer thread with no data (should not crash)
// void test_writer_no_data() {
//     std::cout << "Running test_writer_no_data...\n";

//     IndexConfig cfg(
//         10,                     // links per chunk
//         5,                      // chunks
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     SharedState shared{CheckpointManager(cfg)};
//     auto &cm = shared.checkpoint_manager;

//     // Mark readers as finished immediately
//     shared.active_readers = 0;

//     WriterThreadArgs wargs(0, shared, cm.chunkWriters());

//     // Writer should exit gracefully even with no data
//     std::thread writer([&]() {
//         cm.writerThread(&wargs);
//     });

//     writer.join();

//     // Check that write folder may still exist but no bloom files
//     int found = 0;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) found++;
//     }

//     assert(found == 0 && "No chunks should be written when there is no data");
//     std::cout << "PASS\n";
// }

// // Test writer with concurrent readers
// void test_writer_with_readers() {
//     std::cout << "Running test_writer_with_readers...\n";

//     IndexConfig cfg(
//         2,
//         5,
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     SharedState shared{CheckpointManager(cfg)};
//     auto &cm = shared.checkpoint_manager;

//     ReaderThreadArgs rargs(0, shared);
//     WriterThreadArgs wargs(0, shared, cm.chunkWriters());

//     // Launch reader and writer simultaneously
//     std::thread reader([&]() {
//         cm.readerThread(&rargs);
//         shared.active_readers--;
//     });

//     std::thread writer([&]() {
//         cm.writerThread(&wargs);
//     });

//     reader.join();
//     writer.join();

//     // Validate at least one chunk written
//     int written = 0;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) written++;
//     }

//     assert(written >= 1 && "Writer should write at least one chunk when readers provide data");
//     std::cout << "PASS\n";
// }

// void test_persistence() {
//     std::cout << "Running test_persistence...\n";

//     IndexConfig cfg(
//         2,
//         5,
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     // Write initial data
//     {
//         SharedState shared{CheckpointManager(cfg)};
//         auto &cm = shared.checkpoint_manager;

//         ReaderThreadArgs rargs(0, shared);
//         WriterThreadArgs wargs(0, shared);

//         std::thread reader([&]() { cm.readerThread(&rargs); shared.active_readers--; });
//         std::thread writer([&]() { cm.writerThread(&wargs); });

//         reader.join();
//         writer.join();
//     }

//     // Reload checkpoint manager
//     SharedState shared_reload{CheckpointManager(cfg)};
//     auto &cm_reload = shared_reload.checkpoint_manager;

//     // Ensure bloom files still exist
//     int found = 0;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) found++;
//     }

//     assert(found >= 1 && "Persisted chunks should exist after reload");
//     std::cout << "PASS\n";
// }

// void test_crash_recovery() {
//     std::cout << "Running test_crash_recovery...\n";

//     IndexConfig cfg(
//         1,  // small → more chunks
//         10,
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     clean(cfg.write_folder.cstr());

//     // Step 1: start writing but exit immediately to simulate crash
//     {
//         SharedState shared{CheckpointManager(cfg)};
//         auto &cm = shared.checkpoint_manager;

//         ReaderThreadArgs rargs(0, shared);
//         WriterThreadArgs wargs(0, shared);

//         std::thread reader([&]() { cm.readerThread(&rargs); shared.active_readers--; });
//         std::thread writer([&]() { cm.writerThread(&wargs); });

//         // simulate crash by joining reader only
//         reader.join();
//         // writer is terminated early (in real scenario, it could crash)
//     }

//     // Step 2: restart manager and finish writing
//     {
//         SharedState shared{CheckpointManager(cfg)};
//         auto &cm = shared.checkpoint_manager;

//         ReaderThreadArgs rargs(0, shared);
//         WriterThreadArgs wargs(0, shared);

//         std::thread reader([&]() { cm.readerThread(&rargs); shared.active_readers--; });
//         std::thread writer([&]() { cm.writerThread(&wargs); });

//         reader.join();
//         writer.join();
//     }

//     // Ensure at least one chunk exists after recovery
//     int found = 0;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) found++;
//     }

//     assert(found >= 1 && "Crash recovery: chunks should exist after restart");
//     std::cout << "PASS\n";
// }

// void test_clearing() {
//     std::cout << "Running test_clearing...\n";

//     IndexConfig cfg(
//         2,
//         5,
//         "storage/test/crawler",
//         "storage/test/index"
//     );

//     // First write some data
//     SharedState shared{CheckpointManager(cfg)};
//     auto &cm = shared.checkpoint_manager;

//     ReaderThreadArgs rargs(0, shared);
//     WriterThreadArgs wargs(0, shared);

//     std::thread reader([&]() { cm.readerThread(&rargs); shared.active_readers--; });
//     std::thread writer([&]() { cm.writerThread(&wargs); });

//     reader.join();
//     writer.join();

//     // Ensure some files exist
//     bool exists_before = false;
//     for (int i = 0; i < cfg.num_chunks; i++) {
//         std::string path = std::string(cfg.write_folder.cstr()) + "/S_tier/" + std::to_string(i)
//         + "/bloom.dat"; if (fileExists(path)) { exists_before = true; break; }
//     }
//     assert(exists_before && "Files should exist before clearing");

//     // Clear folder
//     clean(cfg.write_folder.cstr());

//     // Ensure folder is gone
//     bool exists_after = std::filesystem::exists(cfg.write_folder.cstr());
//     assert(!exists_after && "Files should be deleted after clearing");
//     std::cout << "PASS\n";
// }

// int main() {
//     test_end_to_end();
//     test_multiple_chunks();
//     test_multiple_writers();
//     test_writer_no_data();
//     test_writer_with_readers();
//     test_persistence();
//     test_crash_recovery();
//     test_clearing();

//     std::cout << "\nAll tests passed \n";
//     return 0;
// }