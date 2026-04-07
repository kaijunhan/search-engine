/**
 * Test for DiskQueue<DiscoveredLink>
 */
#include "cxxopts.hpp"
#include "disk_queue.h"
#include "types.h"
#include <cassert>
#include <dirent.h>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace std;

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

void testPushPopSingle(const string &base) {
    const string folder = base + "/single";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    DiscoveredLink in{PreCrawlData{1, false, false}, "https://testurl.com"};
    q.push(in);
    assert(q.size() == 1);
    DiscoveredLink out = q.pop();
    assert(q.size() == 0);
    assert(out.data.dist_from_seed() == in.data.dist_from_seed());
    assert(out.link == in.link);
    cout << "testPushPopSingle passed\n";
}

void testFIFOOrder(const string &base) {
    const string folder = base + "/fifo";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    vector<DiscoveredLink> inserted;
    for (int i = 0; i < 10; ++i) {
        DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                         "https://url" + to_string(i) + ".com"};
        q.push(d);
        inserted.push_back(d);
    }
    assert(q.size() == 10);
    for (int i = 0; i < 10; ++i) {
        DiscoveredLink out = q.pop();
        assert(out.data.dist_from_seed() == inserted[i].data.dist_from_seed());
        assert(out.link == inserted[i].link);
        assert(q.size() == (size_t)(9 - i));
    }
    assert(q.size() == 0);
    cout << "testFIFOOrder passed\n";
}

void testSizeTracking(const string &base) {
    const string folder = base + "/size";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    assert(q.size() == 0);
    for (int i = 0; i < 100; ++i) {
        q.push(DiscoveredLink{{1, false, false}, "https://testurl.com"});
        assert(q.size() == (size_t)(i + 1));
    }
    for (int i = 99; i >= 0; --i) {
        q.pop();
        assert(q.size() == (size_t)i);
    }
    cout << "testSizeTracking passed\n";
}

void testLargeVolume(const string &base) {
    const string folder = base + "/large";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    const int N = 1000;
    for (int i = 0; i < N; ++i) {
        q.push(DiscoveredLink{{static_cast<uint8_t>(i % MAX_DIST_ALLOWED), false, false},
                              "https://testurl" + to_string(i) + ".com"});
    }
    assert(q.size() == N);
    for (int i = 0; i < N; ++i) {
        DiscoveredLink out = q.pop();
        assert(out.data.dist_from_seed() == static_cast<uint8_t>(i % MAX_DIST_ALLOWED));
        assert(out.link == "https://testurl" + to_string(i) + ".com");
    }
    assert(q.size() == 0);
    cout << "testLargeVolume passed\n";
}

void testPersistence(const string &base) {
    const string folder = base + "/persist";
    initFolder(folder);
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < 10; ++i) {
            q.push(DiscoveredLink{{static_cast<uint8_t>(i), false, false},
                                  "https://persist" + to_string(i) + ".com"});
        }
        assert(q.size() == 10);
    }
    {
        DiskQueue<DiscoveredLink> q(folder);
        assert(q.size() == 10);
        for (int i = 0; i < 10; ++i) {
            DiscoveredLink out = q.pop();
            assert(out.data.dist_from_seed() == static_cast<uint8_t>(i));
            assert(out.link == "https://persist" + to_string(i) + ".com");
        }
        assert(q.size() == 0);
    }
    cout << "testPersistence passed\n";
}

void testInterleavedPushPop(const string &base) {
    const string folder = base + "/interleaved";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    vector<DiscoveredLink> expected;
    for (int i = 0; i < 5; ++i) {
        DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                         "https://url" + to_string(i) + ".com"};
        q.push(d);
        expected.push_back(d);
    }
    for (int i = 0; i < 3; ++i) {
        DiscoveredLink out = q.pop();
        assert(out.link == expected.front().link);
        expected.erase(expected.begin());
    }
    for (int i = 5; i < 10; ++i) {
        DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                         "https://url" + to_string(i) + ".com"};
        q.push(d);
        expected.push_back(d);
    }
    assert(q.size() == expected.size());
    while (q.size()) {
        DiscoveredLink out = q.pop();
        assert(out.link == expected.front().link);
        expected.erase(expected.begin());
    }
    assert(q.size() == 0);
    cout << "testInterleavedPushPop passed\n";
}

void testMultipleChunks(const string &base) {
    const string folder = base + "/multichunk";
    initFolder(folder);
    DiskQueue<DiscoveredLink> q(folder);
    DiscoveredLink sample{{1, false, false}, "https://x.com"};
    const int entry_size = sizeof(uint32_t) + sample.encodingSize();
    const int N = (DiskQueue<DiscoveredLink>::DEFAULT_FILESIZE / entry_size) * 3; // 3 chunks worth
    for (int i = 0; i < N; ++i) {
        q.push(DiscoveredLink{{static_cast<uint8_t>(i % MAX_DIST_ALLOWED), false, false},
                              "https://chunk" + to_string(i) + ".com"});
    }
    assert(q.size() == (size_t)N);
    for (int i = 0; i < N; ++i) {
        DiscoveredLink out = q.pop();
        assert(out.data.dist_from_seed() == static_cast<uint8_t>(i % MAX_DIST_ALLOWED));
        assert(out.link == "https://chunk" + to_string(i) + ".com");
    }
    assert(q.size() == 0);
    cout << "testMultipleChunks passed\n";
}

int main(int argc, char *argv[]) {
    cxxopts::Options options("DiskQueue<DiscoveredLink>Test", "Test DiskQueue<DiscoveredLink>");
    options.add_options()("h,help", "Print help")(
        "f,folder", "Folder to use for tests",
        cxxopts::value<string>()->default_value("/tmp/test_disk_queue"));
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }
    const string folder = result["folder"].as<string>();
    mkdir(folder.c_str(), 0755);

    testPushPopSingle(folder);
    testFIFOOrder(folder);
    testSizeTracking(folder);
    testLargeVolume(folder);
    testPersistence(folder);
    testInterleavedPushPop(folder);
    testMultipleChunks(folder);

    cout << "\nAll DiskQueue<DiscoveredLink> tests passed!\n\n";
    return 0;
}