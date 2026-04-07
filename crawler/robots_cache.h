#pragma once

#include "Robots.h"
#include "lock.h"
#include "lru_cache.h"
#include "smart_ptr.h"

class RobotsCache {
  public:
    struct Entry {
        Self::string host;
        Self::UniquePtr<RobotsTxt> robots;
        bool allow_all;
        bool reject_all;

        Entry(Self::string &&h)
            : host(std::move(h)), robots(), allow_all(false), reject_all(false) {};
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
    Self::Mutex mutex;
    LRUCache<Entry> cache;

    explicit RobotsCache(uint32_t cache_size = LRUCache<Entry>::max_cache_size)
        : cache(cache_size) {}

    bool contains(const Self::string_view host) const { return cache.contains(host); }

    Entry *find(const Self::string_view host) { return cache.find(host); }

    void insert(Entry &&entry) { cache.insert(std::move(entry)); }

    bool erase(const Self::string_view host) { return cache.erase(host); }
};
