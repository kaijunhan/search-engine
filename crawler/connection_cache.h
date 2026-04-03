#pragma once

#include "LinuxGet.h"
#include "lru_cache.h"
#include "smart_ptr.h"

struct ConnectionCache {
    struct Entry {
        Self::string host;
        Self::UniquePtr<SocketWrapper> socket;

        Entry() = default;
        Entry(Self::string h, Self::UniquePtr<SocketWrapper> &&socket_ptr)
            : host(std::move(h)), socket(std::move(socket_ptr)) {}
    };

    LRUCache<Entry> cache;

    explicit ConnectionCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size)
        : cache(cache_size) {}

    const Entry *find(const Self::string_view &host) { return cache.find(host); }

    bool take(const Self::string_view &host, Entry &out) { return cache.take(host, out); }

    void insert(const Self::string &host, Self::UniquePtr<SocketWrapper> &&socket) {
        cache.insert(Entry(host, std::move(socket)));
    }

    bool erase(const Self::string_view &host) { return cache.erase(host); }
};
