/**
 * Test for FrontierStore
 */
#include "cxxopts.hpp"
#include "frontier_store.h"
#include "types.h"
#include <cassert>
#include <dirent.h>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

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
    FrontierStore &q = FrontierStore::make(folder);
    DiscoveredLink in{{1, false, false}, "https://testurl.com"};
    q.insert(in, LinkTierList::A_tier);
    assert(q.size(LinkTierList::A_tier) == 1);
    assert(q.size() >= 1);
    DiscoveredLink out = *q.get(LinkTierList::A_tier);
    assert(out.data.dist_from_seed() == in.data.dist_from_seed());
    assert(out.link == in.link);
    assert(q.size(LinkTierList::A_tier) == 0);
    cout << "testInsertAndGetSingleTier passed\n";
}

void testSizeTrackingPerTier(const string &base) {
    const string folder = base + "/size";
    initFolder(folder);
    FrontierStore &q = FrontierStore::make(folder);
    for (const auto tier : FrontierStore::subfolder_tiers) {
        assert(q.size(tier) == 0);
    }
    q.insert(DiscoveredLink{{1, false, false}, "https://s.com"}, LinkTierList::S_tier);
    q.insert(DiscoveredLink{{1, false, false}, "https://a.com"}, LinkTierList::A_tier);
    q.insert(DiscoveredLink{{1, false, false}, "https://a2.com"}, LinkTierList::A_tier);
    q.insert(DiscoveredLink{{1, false, false}, "https://b.com"}, LinkTierList::B_tier);
    assert(q.size(LinkTierList::S_tier) == 1);
    assert(q.size(LinkTierList::A_tier) == 2);
    assert(q.size(LinkTierList::B_tier) == 1);
    assert(q.size(LinkTierList::C_tier) == 0);
    assert(q.size(LinkTierList::D_tier) == 0);
    assert(q.size() == 4);
    for (const auto tier : FrontierStore::subfolder_tiers) {
        while (q.size(tier))
            q.get(tier);
    }
    assert(q.size() == 0);
    cout << "testSizeTrackingPerTier passed\n";
}

void testFIFOPerTier(const string &base) {
    const string folder = base + "/fifo";
    initFolder(folder);
    FrontierStore &q = FrontierStore::make(folder);
    vector<DiscoveredLink> inserted;
    for (int i = 0; i < 10; ++i) {
        DiscoveredLink d{{static_cast<uint8_t>(i), false, false},
                         "https://url" + to_string(i) + ".com"};
        q.insert(d, LinkTierList::B_tier);
        inserted.push_back(d);
    }
    for (int i = 0; i < 10; ++i) {
        DiscoveredLink out = *q.get(LinkTierList::B_tier);
        assert(out.data.dist_from_seed() == inserted[i].data.dist_from_seed());
        assert(out.link == inserted[i].link);
    }
    assert(q.size(LinkTierList::B_tier) == 0);
    cout << "testFIFOPerTier passed\n";
}

void testAllTiers(const string &base) {
    const string folder = base + "/alltiers";
    initFolder(folder);
    FrontierStore &q = FrontierStore::make(folder);
    for (int i = 0; i < FrontierStore::NUM_TIERS; ++i) {
        auto tier = static_cast<LinkTierList>(i);
        q.insert(DiscoveredLink{{static_cast<uint8_t>(i), false, false},
                                "https://tier" + to_string(i) + ".com"},
                 tier);
    }
    assert(q.size() == FrontierStore::NUM_TIERS);
    for (int i = 0; i < FrontierStore::NUM_TIERS; ++i) {
        auto tier = static_cast<LinkTierList>(i);
        assert(q.size(tier) == 1);
        DiscoveredLink out = *q.get(tier);
        assert(out.data.dist_from_seed() == static_cast<uint8_t>(i));
        assert(out.link == "https://tier" + to_string(i) + ".com");
        assert(q.size(tier) == 0);
    }
    assert(q.size() == 0);
    cout << "testAllTiers passed\n";
}

void testTotalSizeAggregation(const string &base) {
    const string folder = base + "/aggregation";
    initFolder(folder);
    FrontierStore &q = FrontierStore::make(folder);
    size_t expected_total = 0;
    for (int i = 0; i < 50; ++i) {
        auto tier = static_cast<LinkTierList>(i % FrontierStore::NUM_TIERS);
        q.insert(DiscoveredLink{{1, false, false}, "https://url" + to_string(i) + ".com"}, tier);
        ++expected_total;
        assert(q.size() == expected_total);
    }
    while (q.size()) {
        auto tier = static_cast<LinkTierList>(rand() % FrontierStore::NUM_TIERS);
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
        FrontierStore &q = FrontierStore::make(folder);
        q.insert(DiscoveredLink{{1, false, false}, "https://persist-s.com"}, LinkTierList::S_tier);
        q.insert(DiscoveredLink{{2, false, false}, "https://persist-a.com"}, LinkTierList::A_tier);
        assert(q.size() == 2);
    }
    {
        FrontierStore &q = FrontierStore::make(folder);
        assert(q.size() == 2);
        assert(q.size(LinkTierList::S_tier) == 1);
        assert(q.size(LinkTierList::A_tier) == 1);
        DiscoveredLink s = *q.get(LinkTierList::S_tier);
        assert(s.link == "https://persist-s.com");
        DiscoveredLink a = *q.get(LinkTierList::A_tier);
        assert(a.link == "https://persist-a.com");
        assert(q.size() == 0);
    }
    cout << "testPersistence passed\n";
}

int main(int argc, char *argv[]) {
    cxxopts::Options options("FrontierStoreTest", "Test FrontierStore");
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

    cout << "\nAll FrontierStore tests passed!\n";
    return 0;
}