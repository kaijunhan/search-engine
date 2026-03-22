// /**
//  * Crash recovery tests for DiskQueue
//  */
// #include "cxxopts.hpp"
// #include "disk_queue.h"
// #include <cassert>
// #include <dirent.h>
// #include <iostream>
// #include <string>
// #include <sys/stat.h>
// #include <sys/wait.h>
// #include <unistd.h>
// #include <signal.h>

// using namespace std;

// void clearFolder(const string &folder) {
//     DIR *dir = opendir(folder.c_str());
//     if (!dir)
//         return;
//     struct dirent *entry;
//     while ((entry = readdir(dir)) != nullptr) {
//         string name = entry->d_name;
//         if (name == "." || name == "..")
//             continue;
//         string path = folder + "/" + name;
//         struct stat st;
//         stat(path.c_str(), &st);
//         if (S_ISDIR(st.st_mode)) {
//             clearFolder(path);
//             rmdir(path.c_str());
//         } else {
//             unlink(path.c_str());
//         }
//     }
//     closedir(dir);
// }

// void initFolder(const string &folder) {
//     clearFolder(folder);
//     mkdir(folder.c_str(), 0755);
// }

// // run fn in child, kill after random delay between min_ms and max_ms
// // returns true if killed, false if exited normally
// bool runAndMaybeKill(auto fn, int min_ms, int max_ms) {
//     pid_t pid = fork();
//     if (pid == 0) {
//         fn();
//         exit(0);
//     }
//     int delay_us = (min_ms + rand() % (max_ms - min_ms + 1)) * 1000;
//     usleep(delay_us);
//     // check if already exited
//     int status;
//     pid_t result = waitpid(pid, &status, WNOHANG);
//     if (result == 0) {
//         // still running — kill it
//         kill(pid, SIGKILL);
//         waitpid(pid, &status, 0);
//         return true;
//     }
//     return false;
// }

// // -----------------------------------------------------------------------
// // Crash Recovery Tests
// // -----------------------------------------------------------------------

// void testCrashDuringFirstInit(const string &base, int iterations) {
//     cerr << "testCrashDuringFirstInit (" << iterations << " iterations)\n";
//     for (int iter = 0; iter < iterations; ++iter) {
//         const string folder = base + "/crash_first_init";
//         initFolder(folder); // always start clean

//         runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 q.push(LinkData(1, "https://init.com"));
//             },
//             0, 2);

//         // folder may be dirty from crash — DiskQueue must handle it
//         try {
//             DiskQueue q(folder); // this is what we're testing
//             assert(q.size() <= 1);
//             while (!q.empty()) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//             }
//             cerr << "  iter=" << iter << " ok\n";
//         } catch (const exception &e) {
//             cerr << "  FAILED iter=" << iter << ": " << e.what() << "\n";
//             assert(false);
//         }
//     }
//     cout << "testCrashDuringFirstInit passed\n";
// }

// void testCrashDuringPush(const string &base, int iterations) {
//     cerr << "testCrashDuringPush (" << iterations << " iterations)\n";
//     const string folder = base + "/crash_push";
//     initFolder(folder);

//     for (int iter = 0; iter < iterations; ++iter) {
//         // push 20 known links cleanly first
//         size_t before;
//         {
//             DiskQueue q(folder);
//             before = q.size();
//             for (int i = 0; i < 20; ++i) {
//                 q.push(LinkData(1, "https://clean.com"));
//             }
//         }

//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 // push enough to span many chunks and take a while
//                 for (int i = 0; i < 50000; ++i) {
//                     q.push(LinkData(1, "https://crash" + to_string(i) + ".com"));
//                 }
//             },
//             0, 10); // wider kill window

//         {
//             DiskQueue q(folder);
//             size_t after = q.size();
//             assert(after >= before + 20); // committed 20 must survive

//             int count = 0;
//             while (!q.empty()) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//                 ++count;
//             }
//             assert((size_t)count == after);
//             if (was_killed) {
//                 cerr << "  iter=" << iter << " killed, size=" << after
//                      << " pushed=" << (after - before - 20) << " extra\n";
//             } else {
//                 cerr << "  iter=" << iter << " completed normally, size=" << after << "\n";
//             }
//         }
//     }
//     cout << "testCrashDuringPush passed\n";
// }

// void testCrashDuringPop(const string &base, int iterations) {
//     cerr << "testCrashDuringPop (" << iterations << " iterations)\n";
//     const string folder = base + "/crash_pop";

//     for (int iter = 0; iter < iterations; ++iter) {
//         initFolder(folder);

//         // push enough entries to make popping take a while
//         // spanning multiple chunks to stress chunk deletion too
//         const int N = 10000;
//         {
//             DiskQueue q(folder);
//             for (int i = 0; i < N; ++i) {
//                 q.push(
//                     LinkData(static_cast<uint8_t>(i % 256), "https://pop" + to_string(i) + ".com"));
//             }
//             assert(q.size() == N);
//         }

//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 while (!q.empty()) {
//                     q.pop();
//                 }
//             },
//             0, 10); // wider kill window

//         {
//             DiskQueue q(folder);
//             size_t remaining = q.size();
//             assert(remaining <= N);

//             // verify remaining entries are readable and uncorrupted
//             int count = 0;
//             while (!q.empty()) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//                 ++count;
//             }
//             assert((size_t)count == remaining);
//             if (was_killed) {
//                 cerr << "  iter=" << iter << " killed, remaining=" << remaining
//                      << " (popped=" << (N - remaining) << ")\n";
//             } else {
//                 cerr << "  iter=" << iter << " completed normally\n";
//             }
//         }
//     }
//     cout << "testCrashDuringPop passed\n";
// }

// void testCrashAtChunkBoundary(const string &base, int iterations) {
//     cerr << "testCrashAtChunkBoundary (" << iterations << " iterations)\n";
//     const string folder = base + "/crash_chunk";

//     const int entries_to_fill = (DiskQueue::FILESIZE - 32) / 25;

//     for (int iter = 0; iter < iterations; ++iter) {
//         initFolder(folder);

//         // fill almost a full chunk
//         {
//             DiskQueue q(folder);
//             for (int i = 0; i < entries_to_fill - 10; ++i) {
//                 q.push(LinkData(1, "https://boundary.com"));
//             }
//         }

//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 // push enough to cross chunk boundary multiple times
//                 for (int i = 0; i < 500; ++i) {
//                     q.push(LinkData(1, "https://newchunk" + to_string(i) + ".com"));
//                 }
//             },
//             0, 3);

//         {
//             DiskQueue q(folder);
//             size_t size = q.size();
//             assert(size >= (size_t)(entries_to_fill - 10));

//             int count = 0;
//             while (!q.empty()) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//                 ++count;
//             }
//             assert((size_t)count == size);
//             if (was_killed) {
//                 cerr << "  iter=" << iter << " killed at boundary, size=" << size << "\n";
//             }
//         }
//     }
//     cout << "testCrashAtChunkBoundary passed\n";
// }

// void testCrashDuringChunkDeletion(const string &base, int iterations) {
//     cerr << "testCrashDuringChunkDeletion (" << iterations << " iterations)\n";
//     const string folder = base + "/crash_delete";
//     initFolder(folder);

//     const int entries_to_fill = (DiskQueue::FILESIZE - 32) / 25;
//     const int push_per_iter = entries_to_fill * 5;
//     const int pop_per_iter = entries_to_fill * 8; // pop more than we push to eventually drain

//     for (int iter = 0; iter < iterations; ++iter) {
//         // push without draining
//         {
//             DiskQueue q(folder);
//             for (int i = 0; i < push_per_iter; ++i) {
//                 q.push(LinkData(1, "https://delete" + to_string(i) + ".com"));
//             }
//             cerr << "  iter=" << iter << " pre-crash size=" << q.size() << "\n";
//         }

//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 int count = 0;
//                 while (!q.empty() && count < pop_per_iter) {
//                     q.pop();
//                     ++count;
//                 }
//             },
//             0, 15);

//         // verify integrity only — do NOT drain
//         {
//             DiskQueue q(folder);
//             size_t remaining = q.size();

//             // spot check first 100 entries are readable
//             int checked = 0;
//             while (!q.empty() && checked < 100) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//                 ++checked;
//             }

//             if (was_killed) {
//                 cerr << "  iter=" << iter << " killed, remaining=" << remaining << "\n";
//             } else {
//                 cerr << "  iter=" << iter << " completed normally, remaining=" << remaining << "\n";
//             }
//         }
//     }
//     cout << "testCrashDuringChunkDeletion passed\n";
// }

// void testCrashDuringMixedOps(const string &base, int iterations) {
//     cerr << "testCrashDuringMixedOps (" << iterations << " iterations)\n";
//     const string folder = base + "/crash_mixed";
//     initFolder(folder);

//     for (int iter = 0; iter < iterations; ++iter) {
//         bool was_killed = runAndMaybeKill(
//             [&]() {
//                 DiskQueue q(folder);
//                 for (int i = 0; i < 1000; ++i) {
//                     q.push(LinkData(1, "https://mixed" + to_string(i) + ".com"));
//                     if (i % 3 == 0 && !q.empty()) {
//                         q.pop();
//                     }
//                 }
//             },
//             0, 5);

//         try {
//             DiskQueue q(folder);
//             size_t size = q.size();
//             int count = 0;
//             while (!q.empty()) {
//                 auto link = q.pop();
//                 assert(link.getLink().size() > 0);
//                 ++count;
//             }
//             assert((size_t)count == size);
//             if (was_killed) {
//                 cerr << "  iter=" << iter << " killed during mixed ops, size=" << size << "\n";
//             }
//         } catch (const exception &e) {
//             cerr << "  FAILED iter=" << iter << ": " << e.what() << "\n";
//             assert(false);
//         }
//     }
//     cout << "testCrashDuringMixedOps passed\n";
// }

// int main(int argc, char *argv[]) {
//     srand(time(nullptr));

//     cxxopts::Options options("DiskQueueCrashTest", "Crash recovery tests for DiskQueue");
//     options.add_options()("h,help", "Print help")(
//         "f,folder", "Folder to use for tests",
//         cxxopts::value<string>()->default_value("/tmp/test_disk_queue_crash"))(
//         "i,iterations", "Number of iterations per test",
//         cxxopts::value<int>()->default_value("50"));
//     auto result = options.parse(argc, argv);
//     if (result["help"].as<bool>()) {
//         cout << options.help() << endl;
//         return 0;
//     }
//     const string folder = result["folder"].as<string>();
//     const int iterations = result["iterations"].as<int>();
//     mkdir(folder.c_str(), 0755);

//     testCrashDuringFirstInit(folder, iterations);
//     testCrashDuringPush(folder, iterations);
//     testCrashDuringPop(folder, iterations);
//     testCrashAtChunkBoundary(folder, iterations);
//     testCrashDuringChunkDeletion(folder, iterations);
//     testCrashDuringMixedOps(folder, iterations);

//     cout << "\nAll crash recovery tests passed!\n\n";
//     return 0;
// }