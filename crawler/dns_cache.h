#pragma once

#include "lru_cache.h"

struct DNSCache {
    struct Entry {
        Self::string host;
        uint32_t ip;
        Entry(Self::string h, uint32_t resolved_ip) : host(std::move(h)), ip(resolved_ip) {}
    };

    LRUCache<Entry> cache;

    DNSCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size) : cache(cache_size) {}

    // returns 0 if not found
    uint32_t find(const Self::string_view &host) {
        const auto *entry = cache.find(host);
        if (entry == nullptr) {
            return 0;
        }
        return entry->ip;
    }

    void insert(const Self::string &host, uint32_t ip) { cache.insert(Entry(host, ip)); }
};