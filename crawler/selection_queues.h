#pragma once
#include "Common.h"
#include "circular_buffer.h"
#include "config.h"
#include "lock.h"
#include "types.h"
#include <cstdint>
#include <optional>
#include <sys/socket.h>

/**
Class to store hashed link domains -> allows for splitting up work + controlling rate at which we
hit a domain
*/
class SelectionQueues {
  public:
    SelectionQueues(uint32_t machine_id, uint32_t total_num_machines)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          num_global_queues(num_selection_queues * total_num_machines), index(0), remote_buckets() {
        // NOTE: we have 1 extra space here since this machine itself has a "remote bucket", but we
        // keep it for easier indexing
        remote_buckets.resize(total_num_machines);
    }

    // Insert to local buckets if hash falls in range, otherwise insert to remote buckets
    void insert(DiscoveredLink &&link) {
        const uint32_t global_q = strHash(link.getHostname()) % num_global_queues;
        const uint32_t target = static_cast<uint32_t>(global_q / num_selection_queues);
        if (target == machine_id) {
            const uint32_t local_q = global_q % num_selection_queues;
            Self::LockGuard guard(buckets[local_q].mut);
            buckets[local_q].queue.push(std::move(link));
        } else {
            Self::LockGuard guard(remote_buckets[target].mut);
            remote_buckets[target].queue.push(std::move(link));
        }
    }

    void insertLocal(DiscoveredLink &&link) {
        const uint32_t local_q = strHash(link.getHostname()) % num_selection_queues;
        Self::LockGuard guard(buckets[local_q].mut);
        buckets[local_q].queue.push(std::move(link));
    }

    bool isLocal(const Self::string_view hostname) const {
        const uint32_t global_q = strHash(hostname) % num_global_queues;
        return static_cast<uint32_t>(global_q / num_selection_queues) == machine_id;
    }

    void insertRemote(DiscoveredLink &&link) {
        const uint32_t global_q = strHash(link.getHostname()) % num_global_queues;
        const uint32_t target = static_cast<uint32_t>(global_q / num_selection_queues);
        Self::LockGuard guard(remote_buckets[target].mut);
        remote_buckets[target].queue.push(std::move(link));
    }

    size_t remoteBucketSize(uint32_t target) {
        Self::LockGuard guard(remote_buckets[target].mut);
        return remote_buckets[target].queue.size();
    }

    /**
     * drain remote_buckets[target] and send over an already-connected fd.
     * format: [uint16_t count] then per link: [uint16_t encoded_size][encoded bytes]
     */
    // void drainAndSend(uint32_t target, int fd) {
    //     uint16_t count;
    //     {
    //         Self::LockGuard guard(remote_buckets[target].mut);
    //         count = static_cast<uint16_t>(remote_buckets[target].queue.size());
    //     }
    //     if (count == 0) {
    //         return;
    //     }
    //     sendAll(fd, reinterpret_cast<const char *>(&count), sizeof(uint16_t));
    //     char buf[2048];
    //     DiscoveredLink link;
    //     for (size_t i = 0; i < count; ++i) {
    //         {
    //             Self::LockGuard guard(remote_buckets[target].mut);
    //             link = remote_buckets[target].queue.pull();
    //         }
    //         uint16_t sz = link.encodingSize();
    //         uint16_t written = link.write(buf, buf + sizeof(buf));
    //         assert(written > 0);
    //         sendAll(fd, reinterpret_cast<const char *>(&sz), sizeof(uint16_t));
    //         sendAll(fd, buf, sz);
    //     }
    // }

    uint16_t serializeRemoteFirstLink(uint32_t target, char *buffer, const char *end) {
        Self::LockGuard guard(remote_buckets[target].mut);
        auto tmp = remote_buckets[target].queue.pull();
        return tmp.write(buffer, end);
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

    alignas(64) std::atomic<int> index;

    struct alignas(64) QueueBucket {
        Self::Mutex mut;
        CircularBuffer<DiscoveredLink> queue;
    };

    QueueBucket buckets[num_selection_queues];
    Self::vector<QueueBucket> remote_buckets;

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