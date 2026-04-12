#pragma once

#include "StringLib.h"
#include "config.h"
#include "lru_cache.h"

struct HostnamePenaltyCache {
    struct Entry {
        Self::string host;
        uint32_t count;

        Entry(Self::string &&h, uint32_t c = 1) : host(std::move(h)), count(c) {};
    };
    Self::Mutex mutex;
    LRUCache<Entry> cache;

    explicit HostnamePenaltyCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size)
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

    void forceRefresh(const Self::string_view host) {
        cache.insert(Entry(host, max_links_per_host_per_entry));
    }

    void updateLimit(size_t new_limit) { cache.updateLimit(new_limit); }
};
