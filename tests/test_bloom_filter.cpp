// /**
//  * Tests for Bloomfilter
//  */
// #include "BloomFilter.h"
// #include "StringLib.h"
// #include "cxxopts.hpp"
// #include <cassert>
// #include <dirent.h>
// #include <iostream>
// #include <string>
// #include <sys/stat.h>
// #include <sys/wait.h>
// #include <unistd.h>

// using namespace std;

// bool runAndMaybeKill(auto fn, int min_ms, int max_ms) {
//     pid_t pid = fork();
//     if (pid == 0) {
//         fn();
//         exit(0);
//     }
//     int delay_us = (min_ms + rand() % (max_ms - min_ms + 1)) * 1000;
//     usleep(delay_us);
//     int status;
//     pid_t result = waitpid(pid, &status, WNOHANG);
//     if (result == 0) {
//         kill(pid, SIGKILL);
//         waitpid(pid, &status, 0);
//         return true;
//     }
//     return false;
// }

// // -----------------------------------------------------------------------
// // Basic Correctness Tests
// // -----------------------------------------------------------------------

// void testInsertAndContains() {
//     Bloomfilter bf(1000, 0.01);
//     bf.insert(Self::string("https://example.com"));
//     bf.insert(Self::string("https://google.com"));
//     bf.insert(Self::string("https://github.com"));

//     assert(bf.contains(Self::string("https://example.com")));
//     assert(bf.contains(Self::string("https://google.com")));
//     assert(bf.contains(Self::string("https://github.com")));
//     assert(!bf.contains(Self::string("https://notinserted.com")));
//     cout << "testInsertAndContains passed\n";
// }

// void testNoFalseNegatives() {
//     Bloomfilter bf(10000, 0.01);
//     vector<string> urls;
//     for (int i = 0; i < 1000; ++i) {
//         urls.push_back("https://url" + to_string(i) + ".com");
//         bf.insert(Self::string(urls.back().c_str()));
//     }
//     // every inserted url must be found
//     for (const auto &url : urls) {
//         assert(bf.contains(Self::string(url.c_str())));
//     }
//     cout << "testNoFalseNegatives passed\n";
// }

// void testFalsePositiveRate() {
//     const int N = 10000;
//     Bloomfilter bf(N, 0.01);

//     for (int i = 0; i < N; ++i) {
//         bf.insert(Self::string(("https://inserted" + to_string(i) + ".com").c_str()));
//     }

//     int false_positives = 0;
//     const int checks = 10000;
//     for (int i = 0; i < checks; ++i) {
//         if (bf.contains(Self::string(("https://notinserted" + to_string(i) + ".com").c_str()))) {
//             ++false_positives;
//         }
//     }

//     double fp_rate = (double)false_positives / checks;
//     cerr << "  false positive rate: " << fp_rate << " (expected ~0.01)\n";
//     assert(fp_rate < 0.05); // allow 5x margin
//     cout << "testFalsePositiveRate passed\n";
// }

// void testCombine() {
//     Bloomfilter bf1(1000, 0.01);
//     Bloomfilter bf2(1000, 0.01);

//     bf1.insert(Self::string("https://only-in-bf1.com"));
//     bf2.insert(Self::string("https://only-in-bf2.com"));

//     bf1.combine(bf2);

//     assert(bf1.contains(Self::string("https://only-in-bf1.com")));
//     assert(bf1.contains(Self::string("https://only-in-bf2.com")));
//     cout << "testCombine passed\n";
// }

// // -----------------------------------------------------------------------
// // Persistence Tests
// // -----------------------------------------------------------------------

// void testWriteAndRead(const string &base) {
//     const string filepath = base + "/bloom_basic.dat";

//     Bloomfilter bf(1000, 0.01);
//     bf.insert(Self::string("https://example.com"));
//     bf.insert(Self::string("https://google.com"));
//     bf.write(Self::string(filepath.c_str()));

//     Bloomfilter loaded(Self::string(filepath.c_str()));
//     assert(loaded.contains(Self::string("https://example.com")));
//     assert(loaded.contains(Self::string("https://google.com")));
//     assert(!loaded.contains(Self::string("https://notinserted.com")));
//     cout << "testWriteAndRead passed\n";
// }

// void testWriteAndReadLarge(const string &base) {
//     const string filepath = base + "/bloom_large.dat";
//     const int N = 100000;

//     Bloomfilter bf(N, 0.01);
//     for (int i = 0; i < N; ++i) {
//         bf.insert(Self::string(("https://large" + to_string(i) + ".com").c_str()));
//     }
//     bf.write(Self::string(filepath.c_str()));

//     Bloomfilter loaded(Self::string(filepath.c_str()));
//     for (int i = 0; i < N; ++i) {
//         assert(loaded.contains(Self::string(("https://large" + to_string(i) + ".com").c_str())));
//     }
//     cout << "testWriteAndReadLarge passed\n";
// }

// void testReadCorruptFile(const string &base) {
//     const string filepath = base + "/bloom_corrupt.dat";

//     // write garbage
//     FILE *f = fopen(filepath.c_str(), "wb");
//     uint32_t garbage = 0xDEADBEEF;
//     fwrite(&garbage, sizeof(uint32_t), 1, f);
//     fclose(f);

//     bool threw = false;
//     try {
//         Bloomfilter loaded(Self::string(filepath.c_str()));
//     } catch (const std::runtime_error &) {
//         threw = true;
//     }
//     assert(threw);
//     cout << "testReadCorruptFile passed\n";
// }

// // -----------------------------------------------------------------------
// // Crash Recovery Tests
// // -----------------------------------------------------------------------

// void testCrashDuringWrite(const string &base, int iterations) {
//     cerr << "testCrashDuringWrite (" << iterations << " iterations)\n";
//     const string filepath = base + "/bloom_crash_write.dat";

//     // write a known good bloom filter first
//     {
//         Bloomfilter bf(100000, 0.01);
//         for (int i = 0; i < 1000; ++i) {
//             bf.insert(Self::string(("https://known" + to_string(i) + ".com").c_str()));
//         }
//         bf.write(Self::string(filepath.c_str()));
//     }

//     for (int iter = 0; iter < iterations; ++iter) {
//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 Bloomfilter bf(100000, 0.01);
//                 for (int i = 0; i < 100000; ++i) {
//                     bf.insert(Self::string(("https://crash" + to_string(i) + ".com").c_str()));
//                 }
//                 bf.write(Self::string(filepath.c_str()));
//             },
//             0, 10);

//         if (was_killed) {
//             // file may be in partial state — either old good file or new incomplete file
//             // if magic number is wrong, reading should throw
//             try {
//                 Bloomfilter loaded(Self::string(filepath.c_str()));
//                 // if it loaded successfully, it must not have false negatives
//                 // for whatever was fully committed
//                 cerr << "  iter=" << iter << " killed, file loaded successfully\n";
//             } catch (const std::runtime_error &) {
//                 cerr << "  iter=" << iter << " killed, file corrupt (expected)\n";
//                 // restore known good file for next iteration
//                 Bloomfilter bf(100000, 0.01);
//                 for (int i = 0; i < 1000; ++i) {
//                     bf.insert(Self::string(("https://known" + to_string(i) + ".com").c_str()));
//                 }
//                 bf.write(Self::string(filepath.c_str()));
//             }
//         } else {
//             // completed normally — verify
//             Bloomfilter loaded(Self::string(filepath.c_str()));
//             for (int i = 0; i < 100000; ++i) {
//                 assert(loaded.contains(
//                     Self::string(("https://crash" + to_string(i) + ".com").c_str())));
//             }
//             cerr << "  iter=" << iter << " completed normally\n";
//         }
//     }
//     cout << "testCrashDuringWrite passed\n";
// }

// void testCrashDuringInsert(const string &base, int iterations) {
//     cerr << "testCrashDuringInsert (" << iterations << " iterations)\n";
//     const string filepath = base + "/bloom_crash_insert.dat";

//     for (int iter = 0; iter < iterations; ++iter) {
//         // write a known state
//         vector<string> known_urls;
//         {
//             Bloomfilter bf(1000000, 0.01);
//             for (int i = 0; i < 100; ++i) {
//                 known_urls.push_back("https://known" + to_string(i) + ".com");
//                 bf.insert(Self::string(known_urls.back().c_str()));
//             }
//             bf.write(Self::string(filepath.c_str()));
//         }

//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 Bloomfilter bf(Self::string(filepath.c_str()));
//                 for (int i = 0; i < 1000000; ++i) {
//                     bf.insert(Self::string(("https://insert" + to_string(i) + ".com").c_str()));
//                 }
//                 bf.write(Self::string(filepath.c_str()));
//             },
//             0, 10);

//         if (was_killed) {
//             cerr << "  iter=" << iter << " killed during insert\n";
//             // the write may have been incomplete — file may be corrupt
//             // just verify we can detect it and recover
//             try {
//                 Bloomfilter loaded(Self::string(filepath.c_str()));
//                 cerr << "    file still valid after crash\n";
//             } catch (const std::runtime_error &) {
//                 cerr << "    file corrupt after crash (expected)\n";
//             }
//         } else {
//             Bloomfilter loaded(Self::string(filepath.c_str()));
//             // known urls must still be present
//             for (const auto &url : known_urls) {
//                 assert(loaded.contains(Self::string(url.c_str())));
//             }
//             cerr << "  iter=" << iter << " completed normally\n";
//         }
//     }
//     cout << "testCrashDuringInsert passed\n";
// }

// void testMagicNumberCommit(const string &base) {
//     const string filepath = base + "/bloom_magic.dat";

//     // simulate crash after data written but before magic number committed
//     // by manually writing without the magic number
//     {
//         Bloomfilter bf(1000, 0.01);
//         bf.insert(Self::string("https://example.com"));

//         FILE *f = fopen(filepath.c_str(), "wb");
//         assert(f);
//         uint32_t placeholder = 0; // no magic number
//         fwrite(&placeholder, sizeof(uint32_t), 1, f);
//         // write rest of data manually... just write garbage after placeholder
//         uint32_t num_hash = 7;
//         fwrite(&num_hash, sizeof(uint32_t), 1, f);
//         size_t num_bits = 9585;
//         fwrite(&num_bits, sizeof(size_t), 1, f);
//         fclose(f);
//     }

//     // reading should throw due to missing magic number
//     bool threw = false;
//     try {
//         Bloomfilter loaded(Self::string(filepath.c_str()));
//     } catch (const std::runtime_error &) {
//         threw = true;
//     }
//     assert(threw);
//     cout << "testMagicNumberCommit passed\n";
// }

// void testClear() {
//     Bloomfilter bf(1000, 0.01);
//     bf.insert(Self::string("https://example.com"));
//     bf.insert(Self::string("https://google.com"));

//     assert(bf.contains(Self::string("https://example.com")));
//     assert(bf.contains(Self::string("https://google.com")));

//     bf.clear();

//     assert(!bf.contains(Self::string("https://example.com")));
//     assert(!bf.contains(Self::string("https://google.com")));
//     cout << "testClear passed\n";
// }

// void testClearThenInsert() {
//     Bloomfilter bf(1000, 0.01);
//     for (int i = 0; i < 100; ++i) {
//         bf.insert(Self::string(("https://pre" + to_string(i) + ".com").c_str()));
//     }

//     bf.clear();

//     // pre-clear items should be gone
//     for (int i = 0; i < 100; ++i) {
//         assert(!bf.contains(Self::string(("https://pre" + to_string(i) + ".com").c_str())));
//     }

//     // post-clear inserts should work normally
//     for (int i = 0; i < 100; ++i) {
//         bf.insert(Self::string(("https://post" + to_string(i) + ".com").c_str()));
//     }
//     for (int i = 0; i < 100; ++i) {
//         assert(bf.contains(Self::string(("https://post" + to_string(i) + ".com").c_str())));
//     }
//     cout << "testClearThenInsert passed\n";
// }

// void testClearWriteRead(const string &base) {
//     const string filepath = base + "/bloom_clear.dat";

//     Bloomfilter bf(1000, 0.01);
//     bf.insert(Self::string("https://example.com"));
//     bf.clear();
//     bf.insert(Self::string("https://after-clear.com"));
//     bf.write(Self::string(filepath.c_str()));

//     Bloomfilter loaded(Self::string(filepath.c_str()));
//     assert(!loaded.contains(Self::string("https://example.com")));
//     assert(loaded.contains(Self::string("https://after-clear.com")));
//     cout << "testClearWriteRead passed\n";
// }

// void testClearMultipleTimes() {
//     Bloomfilter bf(1000, 0.01);
//     for (int round = 0; round < 5; ++round) {
//         for (int i = 0; i < 50; ++i) {
//             bf.insert(Self::string(
//                 ("https://round" + to_string(round) + "url" + to_string(i) + ".com").c_str()));
//         }
//         bf.clear();
//         // all should be gone after clear
//         for (int i = 0; i < 50; ++i) {
//             assert(!bf.contains(Self::string(
//                 ("https://round" + to_string(round) + "url" + to_string(i) + ".com").c_str())));
//         }
//     }
//     cout << "testClearMultipleTimes passed\n";
// }

// int main(int argc, char *argv[]) {
//     srand(time(nullptr));

//     cxxopts::Options options("BloomFilterTest", "Tests for Bloomfilter");
//     options.add_options()("h,help", "Print help")(
//         "f,folder", "Folder to use for tests",
//         cxxopts::value<string>()->default_value("/tmp/test_bloom_filter"))(
//         "i,iterations", "Number of iterations per crash test",
//         cxxopts::value<int>()->default_value("20"));
//     auto result = options.parse(argc, argv);
//     if (result["help"].as<bool>()) {
//         cout << options.help() << endl;
//         return 0;
//     }
//     const string folder = result["folder"].as<string>();
//     const int iterations = result["iterations"].as<int>();
//     mkdir(folder.c_str(), 0755);

//     // basic correctness
//     testInsertAndContains();
//     testNoFalseNegatives();
//     testFalsePositiveRate();
//     testCombine();

//     // persistence
//     testWriteAndRead(folder);
//     testWriteAndReadLarge(folder);
//     testReadCorruptFile(folder);

//     // crash recovery
//     testMagicNumberCommit(folder);
//     testCrashDuringWrite(folder, iterations);
//     testCrashDuringInsert(folder, iterations);

//     // clear
//     testClear();
//     testClearThenInsert();
//     testClearWriteRead(folder);
//     testClearMultipleTimes();

//     cout << "\nAll Bloomfilter tests passed!\n\n";
//     return 0;
// }