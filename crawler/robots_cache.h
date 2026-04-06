#pragma once

#include "Robots.h"
#include "lru_cache.h"
#include "smart_ptr.h"

struct RobotsCache {
    struct Entry {
        Self::string host;
        Self::UniquePtr<RobotsTxt> robots;
        bool allow_all;
        bool reject_all;

        Entry() = default;
        Entry(Self::string h, Self::UniquePtr<RobotsTxt> &&robots_entry, bool allow = false,
              bool reject = false)
            : host(std::move(h)), robots(std::move(robots_entry)), allow_all(allow),
              reject_all(reject) {}

        bool isPending() const { return !robots && !reject_all && !allow_all; }
        bool isFetched() const { return robots || reject_all || allow_all; }
        bool isAllowed(const Self::string_view &path) const {
            if (reject_all) {
                return false;
            }
            if (allow_all || !robots) {
                return true;
            }
            if (path.empty()) {
                return robots->PathAllowed(reinterpret_cast<const Utf8 *>("/"));
            }

            Self::string path_copy(path);
            return robots->PathAllowed(reinterpret_cast<const Utf8 *>(path_copy.cstr()));
        }
    };
    Self::Mutex mutex; // for special cases -> not a very clean approach since cache itself is
                       // thread-safe under other conditions
    LRUCache<Entry> cache;

    explicit RobotsCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size)
        : cache(cache_size) {}

    // caller must hold mutex
    const Entry *find(const Self::string_view &host) { return cache.find(host); }

    void markDenied(const Self::string_view &host) {
        cache.insert(Entry(host, Self::UniquePtr<RobotsTxt>(), false, true));
    }

    void markAllowed(const Self::string_view &host) {
        cache.insert(Entry(host, Self::UniquePtr<RobotsTxt>(), true, false));
    }

    void markFetched(const Self::string_view &host, Self::UniquePtr<RobotsTxt> &&robots) {
        cache.insert(Entry(host, std::move(robots), false, false));
    }

    void markPending(const Self::string &host) { cache.insert(Entry(host, {}, false, false)); }

    bool erase(const Self::string_view &host) { return cache.erase(host); }
};
