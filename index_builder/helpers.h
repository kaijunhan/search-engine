#pragma once

#include "BloomFilter.h"
#include "frontier/frontier_store.h"
#include <spdlog/spdlog.h>
#include <sys/stat.h>

struct PeerHost {
    Self::string host;
    uint16_t port;
};

inline bool fileExists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

inline bool insertSeedListLinks(const Self::string &seed_list, FrontierStore &frontier_store,
                                Bloomfilter &bloom_filter) {
    int fd = open(seed_list.cstr(), O_RDONLY);
    if (fd == -1) {
        return false;
    }

    struct stat st;
    fstat(fd, &st);
    size_t filesize = st.st_size;

    char *data = static_cast<char *>(mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0));
    close(fd);

    if (data == MAP_FAILED) {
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
            auto link_data = DiscoveredLink{{0}, url};
            frontier_store.insert(link_data, LinkTierList::S_tier);
            bloom_filter.insert(link_data.link);
            count++;
        }
    }
    munmap(data, filesize);
    SPDLOG_INFO("[main] inserted {} seed links", count);
    return true;
}

inline Self::vector<PeerHost> parseHostFile(const Self::string &hosts_file, const int machine_id) {
    Self::vector<PeerHost> hosts;
    if (hosts_file.size() > 0) {
        FILE *f = fopen(hosts_file.cstr(), "r");
        if (!f) {
            SPDLOG_ERROR("[main] failed to open hosts file: {}", hosts_file.cstr());
            return {};
        }
        constexpr auto buffer_size = 256;
        Self::string s(buffer_size);
        while (fgets(s.data(), sizeof(char) * buffer_size, f)) {
            const size_t colon = s.find(':');
            if (colon == Self::string::npos) {
                continue;
            }
            hosts.pushBack(
                {s.substr(0, colon), static_cast<uint16_t>(std::atoi(s.substr(colon + 1).cstr()))});
        }
        fclose(f);
        if (hosts.empty()) {
            SPDLOG_ERROR("[main] hosts file is empty or malformed");
            return {};
        }
        if (machine_id < 0 || machine_id >= static_cast<int>(hosts.size())) {
            SPDLOG_ERROR("[main] invalid machine id");
            return {};
        }
    }
    return hosts;
}