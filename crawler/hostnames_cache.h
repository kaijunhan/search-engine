#pragma once

#include "config.h"
#include "lru_cache.h"

struct HostnameCache {
    struct Entry {
        Self::string host;
        uint32_t count;

        Entry(Self::string &&h, uint32_t c = 1) : host(std::move(h)), count(c) {};
    };
    Self::Mutex mutex;
    LRUCache<Entry> cache;

    explicit HostnameCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size)
        : cache(cache_size) {}

    bool insertAndCheckAllowed(const Self::string_view host) {
        auto *entry = cache.find(host);
        if (entry == nullptr) {
            cache.insert(Entry{host});
            return true;
        }
        if (entry->count >= max_links_per_host_per_entry) {
            return false;
        }
        entry->count++;
        return true;
    }
};
