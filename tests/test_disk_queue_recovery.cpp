/**
 * Crash recovery tests for DiskQueue<DiscoveredLink>
 */
#include "cxxopts.hpp"
#include "disk_queue.h"
#include "types.h"
#include <cassert>
#include <csignal>
#include <dirent.h>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;

// actual filesize = FILEBLOCK_SIZE * DEFAULT_FILESIZE = 4096 * 1024 = 4MB
static constexpr size_t ACTUAL_FILESIZE =
    DiskQueue<DiscoveredLink>::FILEBLOCK_SIZE * DiskQueue<DiscoveredLink>::DEFAULT_FILESIZE;
static constexpr size_t CHUNK_HEADER_SIZE = sizeof(SingleChunkMetadata);

// compute entries per chunk using actual encoding size
static int entriesPerChunk() {
    DiscoveredLink sample{{1, false, false}, "https://boundary.com"};
    const int entry_size = sizeof(uint32_t) + sample.encodingSize();
    return (ACTUAL_FILESIZE - CHUNK_HEADER_SIZE) / entry_size;
}

void clearFolder(const string &folder) {
    DIR *dir = opendir(folder.c_str());
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        string name = entry->d_name;
        if (name == "." || name == "..")
            continue;
        string path = folder + "/" + name;
        struct stat st;
        stat(path.c_str(), &st);
        if (S_ISDIR(st.st_mode)) {
            clearFolder(path);
            rmdir(path.c_str());
        } else {
            unlink(path.c_str());
        }
    }
    closedir(dir);
}

void initFolder(const string &folder) {
    clearFolder(folder);
    mkdir(folder.c_str(), 0755);
}

bool runAndMaybeKill(auto fn, int min_ms, int max_ms) {
    pid_t pid = fork();
    if (pid == 0) {
        fn();
        exit(0);
    }
    int delay_us = (min_ms + rand() % (max_ms - min_ms + 1)) * 1000;
    usleep(delay_us);
    int status;
    pid_t result = waitpid(pid, &status, WNOHANG);
    if (result == 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        return true;
    }
    return false;
}

void testCrashDuringFirstInit(const string &base, int iterations) {
    cerr << "testCrashDuringFirstInit (" << iterations << " iterations)\n";
    for (int iter = 0; iter < iterations; ++iter) {
        const string folder = base + "/crash_first_init";
        initFolder(folder);

        runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                q.push(DiscoveredLink{{1, false, false}, "https://init.com"});
            },
            1, 10); // min 1ms so process has time to start

        try {
            DiskQueue<DiscoveredLink> q(folder);
            assert(q.size() <= 1);
            while (!q.empty()) {
                auto link = q.pop();
                assert(link.link.size() > 0);
            }
            cerr << "  iter=" << iter << " ok\n";
        } catch (const exception &e) {
            cerr << "  FAILED iter=" << iter << ": " << e.what() << "\n";
            assert(false);
        }
    }
    cout << "testCrashDuringFirstInit passed\n";
}

void testCrashDuringPush(const string &base, int iterations) {
    cerr << "testCrashDuringPush (" << iterations << " iterations)\n";
    const string folder = base + "/crash_push";
    initFolder(folder);

    for (int iter = 0; iter < iterations; ++iter) {
        size_t before;
        {
            DiskQueue<DiscoveredLink> q(folder);
            before = q.size();
            for (int i = 0; i < 20; ++i) {
                q.push(DiscoveredLink{{1, false, false}, "https://clean.com"});
            }
        }

        bool was_killed = runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                for (int i = 0; i < 50000; ++i) {
                    q.push(
                        DiscoveredLink{{1, false, false}, "https://crash" + to_string(i) + ".com"});
                }
            },
            1, 10);

        {
            DiskQueue<DiscoveredLink> q(folder);
            size_t after = q.size();
            assert(after >= before + 20);

            int count = 0;
            while (!q.empty()) {
                auto link = q.pop();
                assert(link.link.size() > 0);
                ++count;
            }
            assert((size_t)count == after);
            if (was_killed) {
                cerr << "  iter=" << iter << " killed, size=" << after
                     << " extra=" << (after - before - 20) << "\n";
            } else {
                cerr << "  iter=" << iter << " completed normally, size=" << after << "\n";
            }
        }
    }
    cout << "testCrashDuringPush passed\n";
}

void testCrashDuringPop(const string &base, int iterations) {
    cerr << "testCrashDuringPop (" << iterations << " iterations)\n";
    const string folder = base + "/crash_pop";

    for (int iter = 0; iter < iterations; ++iter) {
        initFolder(folder);
        const int N = 10000;
        {
            DiskQueue<DiscoveredLink> q(folder);
            for (int i = 0; i < N; ++i) {
                q.push(DiscoveredLink{{static_cast<uint8_t>(i % 256), false, false},
                                      "https://pop" + to_string(i) + ".com"});
            }
            assert(q.size() == N);
        }

        bool was_killed = runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                while (!q.empty()) {
                    q.pop();
                }
            },
            1, 10);

        {
            DiskQueue<DiscoveredLink> q(folder);
            size_t remaining = q.size();
            assert(remaining <= (size_t)N);

            int count = 0;
            while (!q.empty()) {
                auto link = q.pop();
                assert(link.link.size() > 0);
                ++count;
            }
            assert((size_t)count == remaining);
            if (was_killed) {
                cerr << "  iter=" << iter << " killed, remaining=" << remaining
                     << " (popped=" << (N - remaining) << ")\n";
            } else {
                cerr << "  iter=" << iter << " completed normally\n";
            }
        }
    }
    cout << "testCrashDuringPop passed\n";
}

void testCrashAtChunkBoundary(const string &base, int iterations) {
    cerr << "testCrashAtChunkBoundary (" << iterations << " iterations)\n";
    const string folder = base + "/crash_chunk";
    const int entries_to_fill = entriesPerChunk();

    for (int iter = 0; iter < iterations; ++iter) {
        initFolder(folder);

        // push pre-crash entries with dist=1
        {
            DiskQueue<DiscoveredLink> q(folder);
            for (int i = 0; i < entries_to_fill - 10; ++i) {
                q.push(DiscoveredLink{{1, false, false}, "https://boundary.com"});
            }
        }

        bool was_killed = runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                // push across multiple chunk boundaries with dist=2
                for (int i = 0; i < 50000; ++i) {
                    q.push(DiscoveredLink{{2, false, false},
                                          "https://newchunk" + to_string(i) + ".com"});
                }
            },
            0, 30);

        {
            DiskQueue<DiscoveredLink> q(folder);
            size_t size = q.size();

            // pre-crash entries must always survive
            assert(size >= (size_t)(entries_to_fill - 10));

            int count = 0;
            int boundary_count = 0;
            int newchunk_count = 0;
            while (!q.empty()) {
                auto link = q.pop();

                // data integrity — must be one of the two dist values we pushed
                assert(link.data.dist_from_seed() == 1 || link.data.dist_from_seed() == 2);
                assert(link.link.size() > 0);

                // URL must match the dist tag
                if (link.data.dist_from_seed() == 1) {
                    assert(link.link == Self::string("https://boundary.com"));
                    ++boundary_count;
                } else {
                    assert(link.link.size() > 8); // newchunk URLs are longer
                    ++newchunk_count;
                }
                ++count;
            }

            // all pre-crash entries must be present
            assert(boundary_count == entries_to_fill - 10);
            assert((size_t)count == size);

            if (was_killed) {
                cerr << "  iter=" << iter << " killed at boundary, size=" << size
                     << " (boundary=" << boundary_count << " newchunk=" << newchunk_count << ")\n";
            } else {
                cerr << "  iter=" << iter << " completed normally, size=" << size
                     << " (boundary=" << boundary_count << " newchunk=" << newchunk_count << ")\n";
            }
        }
    }
    cout << "testCrashAtChunkBoundary passed\n";
}

void testCrashDuringChunkDeletion(const string &base, int iterations) {
    cerr << "testCrashDuringChunkDeletion (" << iterations << " iterations)\n";
    const string folder = base + "/crash_delete";
    initFolder(folder);

    const int entries_to_fill = entriesPerChunk();
    const int push_per_iter = entries_to_fill * 5;
    const int pop_per_iter = entries_to_fill * 8;

    for (int iter = 0; iter < iterations; ++iter) {
        {
            DiskQueue<DiscoveredLink> q(folder);
            for (int i = 0; i < push_per_iter; ++i) {
                q.push(DiscoveredLink{{1, false, false}, "https://delete" + to_string(i) + ".com"});
            }
            cerr << "  iter=" << iter << " pre-crash size=" << q.size() << "\n";
        }

        bool was_killed = runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                int count = 0;
                while (!q.empty() && count < pop_per_iter) {
                    q.pop();
                    ++count;
                }
            },
            1, 15);

        {
            DiskQueue<DiscoveredLink> q(folder);
            size_t remaining = q.size();

            int checked = 0;
            while (!q.empty() && checked < 100) {
                auto link = q.pop();
                assert(link.link.size() > 0);
                ++checked;
            }

            if (was_killed) {
                cerr << "  iter=" << iter << " killed, remaining=" << remaining << "\n";
            } else {
                cerr << "  iter=" << iter << " completed normally, remaining=" << remaining << "\n";
            }
        }
    }
    cout << "testCrashDuringChunkDeletion passed\n";
}

void testCrashDuringMixedOps(const string &base, int iterations) {
    cerr << "testCrashDuringMixedOps (" << iterations << " iterations)\n";
    const string folder = base + "/crash_mixed";
    initFolder(folder);

    for (int iter = 0; iter < iterations; ++iter) {
        bool was_killed = runAndMaybeKill(
            [&]() {
                DiskQueue<DiscoveredLink> q(folder);
                for (int i = 0; i < 1000; ++i) {
                    q.push(
                        DiscoveredLink{{1, false, false}, "https://mixed" + to_string(i) + ".com"});
                    if (i % 3 == 0 && !q.empty()) {
                        q.pop();
                    }
                }
            },
            1, 10);

        try {
            DiskQueue<DiscoveredLink> q(folder);
            size_t size = q.size();
            int count = 0;
            while (!q.empty()) {
                auto link = q.pop();
                assert(link.link.size() > 0);
                ++count;
            }
            assert((size_t)count == size);
            if (was_killed) {
                cerr << "  iter=" << iter << " killed during mixed ops, size=" << size << "\n";
            }
        } catch (const exception &e) {
            cerr << "  FAILED iter=" << iter << ": " << e.what() << "\n";
            assert(false);
        }
    }
    cout << "testCrashDuringMixedOps passed\n";
}

int main(int argc, char *argv[]) {
    srand(time(nullptr));

    cxxopts::Options options("DiskQueueCrashTest", "Crash recovery tests for DiskQueue");
    options.add_options()("h,help", "Print help")(
        "f,folder", "Folder to use for tests",
        cxxopts::value<string>()->default_value("/tmp/test_disk_queue_crash"))(
        "i,iterations", "Number of iterations per test",
        cxxopts::value<int>()->default_value("50"));
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }
    const string folder = result["folder"].as<string>();
    const int iterations = result["iterations"].as<int>();
    mkdir(folder.c_str(), 0755);

    testCrashDuringFirstInit(folder, iterations);
    testCrashDuringPush(folder, iterations);
    testCrashDuringPop(folder, iterations);
    testCrashAtChunkBoundary(folder, iterations);
    testCrashDuringChunkDeletion(folder, iterations);
    testCrashDuringMixedOps(folder, iterations);

    cout << "\nAll crash recovery tests passed!\n\n";
    return 0;
}