#pragma once
#include "Common.h"
#include "circular_buffer.h"
#include "config.h"
#include "frontier_store.h"
#include "lock.h"
#include "types.h"
#include <cstdint>
#include <cstring>
#include <netinet/in.h>
#include <optional>
#include <sys/socket.h>

/**
Class to store hashed link domains -> allows for splitting up work + controlling rate at which we
hit a domain
*/
class SelectionQueues {
  public:
    SelectionQueues(uint32_t machine_id, uint32_t total_num_machines, FrontierStore &s)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          num_global_queues(num_selection_queues * total_num_machines), index(0), buckets(),
          remote_buckets(), store(s) {
        buckets.reserve(num_selection_queues);
        for (uint32_t i = 0; i < num_selection_queues; ++i) {
            buckets.emplaceBack(max_selection_queue_size);
        }
        // NOTE: we have 1 extra space here since this machine itself has a "remote bucket", but we
        // keep it for easier indexing
        remote_buckets.reserve(total_num_machines);
        for (uint32_t i = 0; i < total_num_machines; ++i) {
            remote_buckets.emplaceBack(max_remote_selection_queue_size);
        }
    }

    // Insert to local buckets if hash falls in range, otherwise insert to remote buckets
    void insert(DiscoveredLink &&link) {
        assert(link.getLinkTier() != LinkTierList::Valid_Count);
        if (link.getLinkTier() == LinkTierList::Discard) [[unlikely]] {
            return;
        }
        const uint32_t global_q = strHash(link.getHostname()) % num_global_queues;
        const uint32_t target = static_cast<uint32_t>(global_q / num_selection_queues);
        if (target == machine_id) {
            const uint32_t local_q = global_q % num_selection_queues;
            Self::LockGuard guard(buckets[local_q].mut);
            if (buckets[local_q].queue.size() >= max_selection_queue_size) {
                // keep track of these links
                store.insert(link);
                return;
            }
            buckets[local_q].queue.push(std::move(link));
        } else {
            Self::LockGuard guard(remote_buckets[target].mut);
            if (remote_buckets[target].queue.size() >= max_remote_selection_queue_size) {
                // discard links that don't belong to us
                return;
            }
            remote_buckets[target].queue.push(std::move(link));
        }
    }

    bool isLocal(const Self::string_view hostname) const {
        const uint32_t global_q = strHash(hostname) % num_global_queues;
        return static_cast<uint32_t>(global_q / num_selection_queues) == machine_id;
    }

    void insertRemote(DiscoveredLink &&link) {
        assert(link.getLinkTier() != LinkTierList::Valid_Count);
        if (link.getLinkTier() == LinkTierList::Discard) [[unlikely]] {
            return;
        }
        const uint32_t global_q = strHash(link.getHostname()) % num_global_queues;
        const uint32_t target = static_cast<uint32_t>(global_q / num_selection_queues);
        Self::LockGuard guard(remote_buckets[target].mut);
        if (remote_buckets[target].queue.size() >= max_remote_selection_queue_size) {
            guard.unlock();
            Self::LockGuard remote_guard(store.remote_mutex);
            store.remote_queue->push(link);
            return;
        }
        remote_buckets[target].queue.push(std::move(link));
    }

    size_t remoteBucketSize(uint32_t target) {
        Self::LockGuard guard(remote_buckets[target].mut);
        return remote_buckets[target].queue.size();
    }

    void refillRemoteFromDisk() {
        Self::LockGuard remote_guard(store.remote_mutex);
        static constexpr size_t max_remote_amt = 4096;
        size_t to_pull = std::min(store.remote_queue->size(), max_remote_amt);

        for (size_t i = 0; i < to_pull; ++i) {
            auto link = store.remote_queue->pop();
            const uint32_t global_q = strHash(link.getHostname()) % num_global_queues;
            const uint32_t target = global_q / num_selection_queues;

            Self::LockGuard bucket_guard(remote_buckets[target].mut);
            if (remote_buckets[target].queue.size() >= max_remote_selection_queue_size) {
                bucket_guard.unlock();
                store.remote_queue->push(link);
                return; // stop; avoid pulling more we can't place
            }
            remote_buckets[target].queue.push(std::move(link));
        }
    }

    uint32_t serializeRemoteLinksBatch(uint32_t target, char *buffer, const char *end) {
        Self::LockGuard guard(remote_buckets[target].mut);
        uint32_t out_bytes = 0;
        const auto start = buffer;
        buffer += sizeof(uint32_t); // reserve for the batch size header
        while (remote_buckets[target].queue.size() > 0) {
            auto next = remote_buckets[target].queue[0].encodingSize();
            if (buffer + next + sizeof(uint8_t) > end) {
                break;
            }
            *buffer++ = next;
            auto tmp = remote_buckets[target].queue.pull();
            tmp.write(buffer, end);
            buffer += next;
            out_bytes += next + sizeof(uint8_t);
        }
        uint32_t out_bytes_n = htonl(out_bytes);
        memcpy(start, &out_bytes_n, sizeof(uint32_t));
        return out_bytes > 0 ? out_bytes + sizeof(uint32_t) : 0;
    }

    std::optional<DiscoveredLink> getNext() {
        for (int i = 0; i < num_selection_queues; ++i) {
            auto old_index = fetchIncrMod(index, num_selection_queues, 0);
            if (buckets[old_index].mut.tryLock()) {
                Self::LockGuard guard(buckets[old_index].mut, Self::LockGuard::Adopt);
                if (buckets[old_index].queue.size() > 0) {
                    return buckets[old_index].queue.pull();
                } else {
                    return std::nullopt;
                }
            }
        }
        return std::nullopt;
    }

  private:
    const uint32_t machine_id;
    const uint32_t total_num_machines;
    const uint32_t num_global_queues;

    alignas(L1CacheSize) std::atomic<int> index;

    struct alignas(L1CacheSize) QueueBucket {
        Self::Mutex mut;
        CircularBuffer<DiscoveredLink> queue;
        QueueBucket(size_t max_size) : mut(), queue(max_size) {}
    };

    Self::vector<QueueBucket> buckets;
    Self::vector<QueueBucket> remote_buckets;
    FrontierStore &store;

    static constexpr int thread_range = num_selection_queues / num_worker_threads;

    static bool sendAll(int fd, const char *buffer, size_t len) {
        size_t sent = 0;
        while (len > 0) {
            ssize_t n = send(fd, buffer + sent, len - sent, MSG_NOSIGNAL);
            if (n <= 0) {
                return false;
            }
            sent += n;
        }
        return true;
    }

    static int fetchIncrMod(std::atomic<int> &num, const int range, const int offset) {
        auto old_val = num.load(std::memory_order_relaxed);
        int new_val;
        do {
            // Cycle within [offset, offset + range)
            int relative = old_val - offset;
            new_val = offset + ((relative + 1) % range);
        } while (!num.compare_exchange_weak(old_val, new_val, std::memory_order_release,
                                            std::memory_order_relaxed));
        return old_val;
    }
};