/**
 * Test for FrontierQueue
 */
#include "cxxopts.hpp"
#include "frontier_queue.h"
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

void testInsertAndGetSingleTier(const string &base) {
    const string folder = base + "/single";
    initFolder(folder);
    FrontierQueue &q = FrontierQueue::make(folder);
    LinkData in(1, "https://testurl.com");
    q.insert(in, LinkTierList::A_tier);
    assert(q.size(LinkTierList::A_tier) == 1);
    assert(q.size() >= 1);
    LinkData out = q.get(LinkTierList::A_tier);
    assert(out.getDist() == in.getDist());
    assert(out.getLink() == in.getLink());
    assert(q.size(LinkTierList::A_tier) == 0);
    cout << "testInsertAndGetSingleTier passed\n";
}

void testSizeTrackingPerTier(const string &base) {
    const string folder = base + "/size";
    initFolder(folder);
    FrontierQueue &q = FrontierQueue::make(folder);
    for (const auto tier : FrontierQueue::subfolder_tiers) {
        assert(q.size(tier) == 0);
    }
    q.insert(LinkData(1, "https://s.com"), LinkTierList::S_tier);
    q.insert(LinkData(1, "https://a.com"), LinkTierList::A_tier);
    q.insert(LinkData(1, "https://a2.com"), LinkTierList::A_tier);
    q.insert(LinkData(1, "https://b.com"), LinkTierList::B_tier);
    assert(q.size(LinkTierList::S_tier) == 1);
    assert(q.size(LinkTierList::A_tier) == 2);
    assert(q.size(LinkTierList::B_tier) == 1);
    assert(q.size(LinkTierList::C_tier) == 0);
    assert(q.size(LinkTierList::D_tier) == 0);
    assert(q.size() == 4);
    for (const auto tier : FrontierQueue::subfolder_tiers) {
        while (q.size(tier))
            q.get(tier);
    }
    assert(q.size() == 0);
    cout << "testSizeTrackingPerTier passed\n";
}

void testFIFOPerTier(const string &base) {
    const string folder = base + "/fifo";
    initFolder(folder);
    FrontierQueue &q = FrontierQueue::make(folder);
    vector<LinkData> inserted;
    for (int i = 0; i < 10; ++i) {
        LinkData d(static_cast<uint8_t>(i), "https://url" + to_string(i) + ".com");
        q.insert(d, LinkTierList::B_tier);
        inserted.push_back(d);
    }
    for (int i = 0; i < 10; ++i) {
        LinkData out = q.get(LinkTierList::B_tier);
        assert(out.getDist() == inserted[i].getDist());
        assert(out.getLink() == inserted[i].getLink());
    }
    assert(q.size(LinkTierList::B_tier) == 0);
    cout << "testFIFOPerTier passed\n";
}

void testAllTiers(const string &base) {
    const string folder = base + "/alltiers";
    initFolder(folder);
    FrontierQueue &q = FrontierQueue::make(folder);
    for (int i = 0; i < FrontierQueue::NUM_TIERS; ++i) {
        auto tier = static_cast<LinkTierList>(i);
        q.insert(LinkData(static_cast<uint8_t>(i), "https://tier" + to_string(i) + ".com"), tier);
    }
    assert(q.size() == FrontierQueue::NUM_TIERS);
    for (int i = 0; i < FrontierQueue::NUM_TIERS; ++i) {
        auto tier = static_cast<LinkTierList>(i);
        assert(q.size(tier) == 1);
        LinkData out = q.get(tier);
        assert(out.getDist() == static_cast<uint8_t>(i));
        assert(out.getLink() == "https://tier" + to_string(i) + ".com");
        assert(q.size(tier) == 0);
    }
    assert(q.size() == 0);
    cout << "testAllTiers passed\n";
}

void testTotalSizeAggregation(const string &base) {
    const string folder = base + "/aggregation";
    initFolder(folder);
    FrontierQueue &q = FrontierQueue::make(folder);
    size_t expected_total = 0;
    for (int i = 0; i < 50; ++i) {
        auto tier = static_cast<LinkTierList>(i % FrontierQueue::NUM_TIERS);
        q.insert(LinkData(1, "https://url" + to_string(i) + ".com"), tier);
        ++expected_total;
        assert(q.size() == expected_total);
    }
    while (q.size()) {
        auto tier = static_cast<LinkTierList>(rand() % FrontierQueue::NUM_TIERS);
        if (q.size(tier)) {
            q.get(tier);
            --expected_total;
            assert(q.size() == expected_total);
        }
    }
    assert(q.size() == 0);
    cout << "testTotalSizeAggregation passed\n";
}

void testPersistence(const string &base) {
    const string folder = base + "/persist";
    initFolder(folder);
    {
        FrontierQueue &q = FrontierQueue::make(folder);
        q.insert(LinkData(1, "https://persist-s.com"), LinkTierList::S_tier);
        q.insert(LinkData(2, "https://persist-a.com"), LinkTierList::A_tier);
        assert(q.size() == 2);
    }
    {
        FrontierQueue &q = FrontierQueue::make(folder);
        assert(q.size() == 2);
        assert(q.size(LinkTierList::S_tier) == 1);
        assert(q.size(LinkTierList::A_tier) == 1);
        LinkData s = q.get(LinkTierList::S_tier);
        assert(s.getLink() == "https://persist-s.com");
        LinkData a = q.get(LinkTierList::A_tier);
        assert(a.getLink() == "https://persist-a.com");
        assert(q.size() == 0);
    }
    cout << "testPersistence passed\n";
}

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierQueueTest", "Test FrontierQueue");
    options.add_options()("h,help", "Print help")(
        "f,folder", "Folder to use for tests",
        cxxopts::value<string>()->default_value("/tmp/test_frontier_queue"));
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }
    const string folder = result["folder"].as<string>();
    mkdir(folder.c_str(), 0755);

    testInsertAndGetSingleTier(folder);
    testSizeTrackingPerTier(folder);
    testFIFOPerTier(folder);
    testAllTiers(folder);
    testTotalSizeAggregation(folder);
    testPersistence(folder);

    cout << "\nAll FrontierQueue tests passed!\n";
    return 0;
}