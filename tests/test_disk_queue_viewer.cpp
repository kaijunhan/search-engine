/**
 * Tests for DiskQueueViewer<DiscoveredLink, uint16_t>
 * Uses DiskQueue to write chunks, then DiskQueueViewer to read them
 */
#include "cxxopts.hpp"
#include "disk_queue.h"
#include "disk_queue_viewer.h"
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

// helper to get chunk path
string chunkPath(const string &folder, uint32_t chunk_num) {
    char filename[32];
    snprintf(filename, sizeof(filename), "chunk_%06u.dat", chunk_num);
    return folder + "/" + filename;
}

// -----------------------------------------------------------------------
// Tests
// -----------------------------------------------------------------------

void testViewerBasic(const string &base) {
    const string folder = base + "/viewer_basic";
    initFolder(folder);

    // write entries via DiskQueue
    vector<DiscoveredLink> inserted;
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < 10; ++i) {
            DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                             "https://url" + to_string(i) + ".com"};
            q.push(d);
            inserted.push_back(d);
        }
    }

    // read via viewer
    DiskQueueViewer<DiscoveredLink, uint16_t> viewer(Self::string(chunkPath(folder, 0)));
    int idx = 0;
    while (!viewer.done()) {
        auto entry = viewer.getNext();
        assert(entry.has_value());
        assert(entry->data.dist_from_seed() == inserted[idx].data.dist_from_seed());
        assert(entry->link == inserted[idx].link);
        ++idx;
    }
    assert(idx == 10);

    // getNext after done returns nullopt
    auto entry = viewer.getNext();
    assert(!entry.has_value());

    cout << "testViewerBasic passed\n";
}

void testViewerEmpty(const string &base) {
    const string folder = base + "/viewer_empty";
    initFolder(folder);

    // create empty queue (creates chunk_000000.dat with just header)
    {
        DiskQueue<DiscoveredLink> q(folder);
    }

    DiskQueueViewer<DiscoveredLink, uint16_t> viewer(Self::string(chunkPath(folder, 0)));
    assert(viewer.done());

    auto entry = viewer.getNext();
    assert(!entry.has_value());

    cout << "testViewerEmpty passed\n";
}

void testViewerMultipleChunks(const string &base) {
    const string folder = base + "/viewer_multichunk";
    initFolder(folder);

    // compute entries per chunk
    DiscoveredLink sample{{1, false, false}, "https://x.com"};
    const int entry_size = sizeof(uint16_t) + sample.encodingSize();
    const int chunk_entries =
        (DiskQueue<DiscoveredLink>::FILEBLOCK_SIZE * DiskQueue<DiscoveredLink>::DEFAULT_FILESIZE -
         sizeof(SingleChunkMetadata)) /
        entry_size;
    const int N = chunk_entries * 3;

    vector<DiscoveredLink> inserted;
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < N; ++i) {
            DiscoveredLink d{{static_cast<uint8_t>(i % 256), false, false},
                             "https://chunk" + to_string(i) + ".com"};
            q.push(d);
            inserted.push_back(d);
        }
    }

    // read each chunk separately with its own viewer
    int global_idx = 0;
    for (uint32_t chunk = 0;; ++chunk) {
        const string path = chunkPath(folder, chunk);
        struct stat st;
        if (stat(path.c_str(), &st) != 0) {
            break;
        }

        DiskQueueViewer<DiscoveredLink, uint16_t> viewer(path);
        while (!viewer.done()) {
            auto entry = viewer.getNext();
            assert(entry.has_value());
            assert(global_idx < static_cast<int>(inserted.size()));
            assert(entry->data.dist_from_seed() == inserted[global_idx].data.dist_from_seed());
            assert(entry->link == inserted[global_idx].link);
            ++global_idx;
        }
    }
    assert(global_idx == N);

    cout << "testViewerMultipleChunks passed\n";
}

void testViewerDataIntegrity(const string &base) {
    const string folder = base + "/viewer_integrity";
    initFolder(folder);

    // push entries with varying dist values and URL lengths
    vector<DiscoveredLink> inserted;
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < 100; ++i) {
            // vary URL length to stress the size encoding
            string url = "https://";
            for (int j = 0; j < i; ++j)
                url += "a";
            url += ".com";
            DiscoveredLink d{{static_cast<uint8_t>(i % 256), false, false}, url};
            q.push(d);
            inserted.push_back(d);
        }
    }

    DiskQueueViewer<DiscoveredLink, uint16_t> viewer(Self::string(chunkPath(folder, 0)));
    int idx = 0;
    while (!viewer.done()) {
        auto entry = viewer.getNext();
        assert(entry.has_value());
        assert(entry->data.dist_from_seed() == inserted[idx].data.dist_from_seed());
        assert(entry->link == inserted[idx].link);
        ++idx;
    }
    assert(idx == 100);

    cout << "testViewerDataIntegrity passed\n";
}

void testViewerConcurrent(const string &base) {
    const string folder = base + "/viewer_concurrent";
    initFolder(folder);

    vector<DiscoveredLink> inserted;
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < 20; ++i) {
            DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                             "https://url" + to_string(i) + ".com"};
            q.push(d);
            inserted.push_back(d);
        }
    }

    // two viewers on the same chunk simultaneously
    DiskQueueViewer<DiscoveredLink, uint16_t> v1(Self::string(chunkPath(folder, 0)));
    DiskQueueViewer<DiscoveredLink, uint16_t> v2(Self::string(chunkPath(folder, 0)));

    // advance v1 by 5
    for (int i = 0; i < 5; ++i) {
        auto entry = v1.getNext();
        assert(entry.has_value());
        assert(entry->data.dist_from_seed() == static_cast<uint8_t>(i));
    }

    // v2 should still be at start
    auto v2_entry = v2.getNext();
    assert(v2_entry.has_value());
    assert(v2_entry->data.dist_from_seed() == 0);

    // v1 should be at index 5
    auto v1_entry = v1.getNext();
    assert(v1_entry.has_value());
    assert(v1_entry->data.dist_from_seed() == 5);

    cout << "testViewerConcurrent passed\n";
}

void testViewerAfterQueuePop(const string &base) {
    const string folder = base + "/viewer_after_pop";
    initFolder(folder);

    vector<DiscoveredLink> inserted;
    {
        DiskQueue<DiscoveredLink> q(folder);
        for (int i = 0; i < 10; ++i) {
            DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                             "https://url" + to_string(i) + ".com"};
            q.push(d);
            inserted.push_back(d);
        }
        // pop a few — viewer should still see all entries since it reads raw chunk
        q.pop();
        q.pop();
    }

    // viewer reads raw chunk file — sees all entries including popped ones
    DiskQueueViewer<DiscoveredLink, uint16_t> viewer(Self::string(chunkPath(folder, 0)));
    int count = 0;
    while (!viewer.done()) {
        auto entry = viewer.getNext();
        assert(entry.has_value());
        assert(entry->link.size() > 0);
        ++count;
    }
    // viewer sees all 10 entries regardless of pops
    assert(count == 10);

    cout << "testViewerAfterQueuePop passed\n";
}

int main(int argc, char *argv[]) {
    cxxopts::Options options("DiskQueueViewerTest", "Tests for DiskQueueViewer");
    options.add_options()("h,help", "Print help")(
        "f,folder", "Folder to use for tests",
        cxxopts::value<string>()->default_value("/tmp/test_disk_queue_viewer"));
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }
    const string folder = result["folder"].as<string>();
    mkdir(folder.c_str(), 0755);

    testViewerBasic(folder);
    testViewerEmpty(folder);
    testViewerMultipleChunks(folder);
    testViewerDataIntegrity(folder);
    testViewerConcurrent(folder);
    testViewerAfterQueuePop(folder);

    cout << "\nAll DiskQueueViewer tests passed!\n\n";
    return 0;
}