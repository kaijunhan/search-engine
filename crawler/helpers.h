#pragma once

#include "BloomFilter.h"
#include "HashTable.h"
#include "IPC.h"
#include "frontier/frontier_store.h"
#include "hashset.h"
#include <spdlog/spdlog.h>
#include <sys/stat.h>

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
            if (url.size() <= MAX_URL_LENGTH_ALLOWED) {
                auto link_data = DiscoveredLink{{0}, url};
                frontier_store.insert(link_data, LinkTierList::S_tier);
                bloom_filter.insert(link_data.link);
                count++;
            }
        }
    }
    munmap(data, filesize);
    SPDLOG_INFO("[main] inserted {} seed links", count);
    return true;
}

inline Self::vector<PeerInfo> parseHostFile(const Self::string &hosts_file, const int machine_id) {
    Self::vector<PeerInfo> hosts;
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
            const auto end = s.find('\n', colon);
            hosts.pushBack({s.substr(0, colon), s.substr(colon + 1, end - colon - 1)});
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

inline Self::HashSet<Self::string> parseBanListFile(const Self::string &file) {
    Self::HashSet<Self::string> ban_list(
        [](const Self::string &a, const Self::string &b) { return a == b; },
        [](const Self::string &key) { return strHash(key); }, 256);

    FILE *f = fopen(file.cstr(), "r");
    if (!f) {
        SPDLOG_ERROR("[main] failed to open ban list file: {}", file.cstr());
        return ban_list;
    }

    constexpr auto buffer_size = 1024;
    Self::string s(buffer_size);
    int count = 0;

    while (fgets(s.data(), buffer_size, f)) {
        size_t len = std::strlen(s.data()); // use data() not cstr()
        if (len > 0 && s[len - 1] == '\n') {
            --len;
        }
        if (len == 0)
            continue;

        Self::string entry(s.data(), len);
        if (entry.empty()) {
            continue;
        }
        SPDLOG_INFO("[main] added {} to banned domains", entry.cstr());
        ban_list.insert(entry);
        count++;
    }

    fclose(f);
    SPDLOG_INFO("[main] loaded {} banned domains", count);
    ban_list.Optimize(2);
    return ban_list;
}

inline Self::HashSet<uint64_t> getEmptyShingles(uint64_t total_num_links) {
    Self::HashSet<uint64_t> res([](const uint64_t a, const uint64_t b) { return a == b; },
                                [](const uint64_t k) { return k; }, total_num_links);
    res.Optimize();
    return res;
}