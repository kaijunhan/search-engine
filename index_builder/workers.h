#pragma once

#include "BloomFilter.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "checkpoint_manager.h"
#include "config.h"
#include "crawler.h"
#include "frontier_store.h"
#include "lock.h"
#include "selection_queues.h"
#include "signals.h"
#include "types.h"
#include <arpa/inet.h>
#include <atomic>
#include <cstdint>
#include <cxxopts.hpp>
#include <dirent.h>
#include <iostream>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

// we align sections of these to a cache line to minimize cache line bouncing
// across different types
struct SharedState {
    FrontierStore &frontier_store;

    SelectionQueues selection_queues;
    static_assert(alignof(SelectionQueues) == 64);

    alignas(64) Self::Mutex signal_mutex;
    MainThreadSignal signal;
    Self::CV signal_cv;
    Self::CV refill_done_cv;

    alignas(64) Self::Mutex frontier_bloom_mutex;
    Bloomfilter frontier_bloom_filter;

    alignas(64) CheckpointManager checkpoint_manager;

    alignas(64) std::atomic<bool> receiver_done{false};
};

struct ThreadArgs {
    int tid;
    const Config config;
    SharedState &shared_state;
};

inline void *workerThread(void *arg) {
    auto *state = reinterpret_cast<ThreadArgs *>(arg);
    auto &[tid, config, shared] = *state;
    Crawler crawler;
    Self::string link;
    uint8_t dist;

    std::cerr << "[thread " << tid << "] started\n";

    while (true) {
        auto [q_num, data] = shared.selection_queues.getNext(tid);
        if (!data.has_value()) {
            // NOTE: this can be a race-condition, but it is harmless (maybe even beneficial)
            // t1 and t2 both get nullopt
            // t1 acquires lock, sends a refill signal to main
            // main refills and resets, then releases the lock
            // t2 now sees a None case and requests another refill
            // good because more empty queues at the same time -> more batches to send
            Self::LockGuard signal_guard(shared.signal_mutex);
            if (shared.signal == MainThreadSignal::None) {
                std::cerr << "[thread " << tid << "] requesting refill from frontier store\n";
                shared.signal = MainThreadSignal::Refill;
                shared.signal_cv.signal();
            }
            std::cerr << "[thread " << tid << "] waiting for refill\n";
            while (shared.signal != MainThreadSignal::None &&
                   shared.signal != MainThreadSignal::Empty) {
                shared.refill_done_cv.wait(shared.signal_mutex);
            }
            if (shared.signal == MainThreadSignal::Empty) {
                std::cerr << "[thread " << tid << "] no work left\n";
                break;
            }
            continue;
        }

        {
            // All SelectionQueues entries are pre-routed to this machine at insert time
            dist = data->data.dist_from_seed;
            link = data->link;
            std::cerr << "[thread " << tid << "] crawling: [" << link << "] dist=" << (int)dist
                      << "\n";

            auto crawl_result = crawler.crawl(link);
            if (crawl_result.size() == 0) {
                std::cerr << "[thread " << tid << "] crawl failed: [" << link << "] because "
                          << crawler.failure_reason << "\n";
                continue;
            }

            std::cerr << "[thread " << tid << "] crawl ok: [" << link
                      << "] response_size=" << crawl_result.size() << "\n";

            HtmlParser parser(crawl_result.cstr(), crawl_result.size());
            // TODO: determine if a parsed page is worth indexing
            // - ignore specific words (maybe a specific hashset blacklist)
            // - word freq? we ignore words with low frequency
            // - length of page

            std::cerr << "[thread " << tid << "] parsed " << parser.links.size() << " links from ["
                      << link << "]\n";
            if (dist < max_seed_dist_depth) {
                int new_links = 0;
                int bloom_hits = 0;
                for (const auto &link_to_explore : parser.links) {
                    {
                        // NOTE: this is not needed, but reduces the number of duplicates in
                        // frontier_store. Its ok if frontier_store has duplicates (might happen on
                        // crash restarts)
                        Self::LockGuard guard(shared.frontier_bloom_mutex);
                        if (shared.frontier_bloom_filter.contains(link_to_explore.URL)) {
                            bloom_hits++;
                            continue;
                        }
                        shared.frontier_bloom_filter.insert(link_to_explore.URL);
                    }
                    const auto link_data =
                        DiscoveredLink({static_cast<uint8_t>(dist + 1)}, link_to_explore.URL);
                    shared.frontier_store.insert(link_data, link_data.getLinkTier());
                    new_links++;
                }
                std::cerr << "[thread " << tid << "] potential new_links=" << new_links
                          << " bloom_hits=" << bloom_hits << "\n";
            } else {
                std::cerr << "[thread " << tid
                          << "] max seed distance depth reached, ignoring outgoing links\n";
            }

            auto action =
                shared.checkpoint_manager.addParsedPage(std::move(parser), std::move(data.value()));
            bool should_exit = false;
            switch (action) {
            case WorkerAction::ExitAndSignalDone: {
                Self::LockGuard signal_guard(shared.signal_mutex);
                if (shared.signal != MainThreadSignal::Done) {
                    shared.signal = MainThreadSignal::Done;
                    shared.signal_cv.signal();
                }
                [[fallthrough]];
            }
            case WorkerAction::Exit:
                should_exit = true;
                [[fallthrough]];
            case WorkerAction::Continue:
                break;
            }
            if (should_exit) {
                break;
            }
        }
    }

    std::cerr << "[thread " << tid << "] exiting\n";
    return nullptr;
}

static bool recvAll(int fd, char *buf, size_t len) {
    size_t size;
    while (len > 0) {
        ssize_t n = recv(fd, buf + size, len - size, 0);
        if (n <= 0) {
            return false;
        }
        size += n;
    }
    return true;
}

struct ReceiverArgs {
    int listen_fd;
    SelectionQueues &selection_queues;
    std::atomic<bool> &receiver_done;
};

inline void *receiverThread(void *arg) {
    auto *args = reinterpret_cast<ReceiverArgs *>(arg);
    char buf[2048];
    std::cerr << "[receiver] started\n";
    constexpr int timeout_duration_ms = 500;
    while (!args->receiver_done.load(std::memory_order_relaxed)) {
        struct pollfd pfd = {args->listen_fd, POLLIN, 0};
        // check poll triggers and ensure its a read event
        if (poll(&pfd, 1, timeout_duration_ms) <= 0 || !(pfd.revents & POLLIN)) {
            continue;
        }

        int peer_fd = accept(args->listen_fd, nullptr, nullptr);
        if (peer_fd < 0) {
            continue;
        }

        uint16_t count;
        if (!recvAll(peer_fd, reinterpret_cast<char *>(&count), sizeof(count))) {
            close(peer_fd);
            continue;
        }
        for (uint16_t i = 0; i < count; ++i) {
            uint16_t sz;
            if (!recvAll(peer_fd, reinterpret_cast<char *>(&sz), sizeof(sz))) {
                break;
            }
            assert(sz <= sizeof(buf));
            if (!recvAll(peer_fd, buf, sz)) {
                break;
            }
            auto link = DiscoveredLink::read(buf, buf + sz);
            args->selection_queues.insertLocal(std::move(link));
        }
        close(peer_fd);
    }
    std::cerr << "[receiver] exiting\n";
    return nullptr;
}
