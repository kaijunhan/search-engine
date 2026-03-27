#pragma once

#include "BloomFilter.h"
#include "frontier/frontier_store.h"
#include <sys/stat.h>

inline bool fileExists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

inline bool insertSeedListLinks(const Self::string &seed_list, FrontierStore &frontier_store,
                                Bloomfilter &bloom_filter) {
    std::cerr << "[main] opening seed file: " << seed_list << "\n";
    int fd = open(seed_list.cstr(), O_RDONLY);
    if (fd == -1) {
        std::cerr << "Failed to open seed file: " << seed_list << "\n";
        return false;
    }

    struct stat st;
    fstat(fd, &st);
    size_t filesize = st.st_size;
    std::cerr << "[main] seed file size: " << filesize << " bytes\n";

    char *data = static_cast<char *>(mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0));
    close(fd);

    if (data == MAP_FAILED) {
        std::cerr << "Failed to mmap seed file\n";
        return false;
    }

    int count = 0;
    const char *cur = data;
    const char *end = data + filesize;
    while (cur < end) {
        while (cur < end && std::isspace(*cur))
            ++cur;
        const char *token_start = cur;
        while (cur < end && !std::isspace(*cur))
            ++cur;
        if (cur > token_start) {
            Self::string url(token_start, cur - token_start);
            std::cerr << "[main] seed: [" << url << "]\n";
            auto link_data = DiscoveredLink{0, url};
            frontier_store.insert(link_data, LinkTierList::S_tier);
            bloom_filter.insert(link_data.link);
            count++;
        }
    }
    munmap(data, filesize);
    std::cerr << "[main] inserted " << count << " seed links\n";
    return true;
}
