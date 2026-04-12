#pragma once

#include "Robots.h"
#include "circular_buffer.h"
#include "link_data.h"
#include "lock.h"
#include "lru_cache.h"
#include "smart_ptr.h"
#include "types.h"

class RobotsCache {
  public:
    struct Entry {
        Self::string host;
        CircularBuffer<DiscoveredLink> pending_robots;
        Self::UniquePtr<RobotsTxt> robots;
        bool allow_all;
        bool reject_all;

        // NOTE: we h take by value here or we face dangling ptrs with the cache
        Entry(Self::string &&h, int queue_size)
            : host(std::move(h)), pending_robots(queue_size), robots(), allow_all(false),
              reject_all(false) {};
        Entry(Self::string &&h, int queue_size, Self::UniquePtr<RobotsTxt> &&robots_entry,
              bool allow = false, bool reject = false)
            : host(std::move(h)), pending_robots(queue_size), robots(std::move(robots_entry)),
              allow_all(allow), reject_all(reject) {}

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
