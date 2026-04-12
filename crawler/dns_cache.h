#pragma once

#include "lru_cache.h"

struct DNSCache {
    struct Entry {
        Self::string host;
        uint32_t ip;
        Entry();
        Entry(Self::string h, uint32_t resolved_ip) : host(std::move(h)), ip(resolved_ip) {}
    };
    Self::Mutex mutex;
    LRUCache<Entry> cache;

    DNSCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size) : cache(cache_size) {}

    uint32_t find(const Self::string_view &host) {
        auto res = cache.find(host);
        if (res == nullptr) {
            return 0;
        }
        return res->ip;
    }

    void insert(const Self::string &host, uint32_t ip) { cache.insert(Entry(host, ip)); }
};