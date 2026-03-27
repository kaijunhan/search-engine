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

/**
Represents all shared state between threads
Is aligned to 64 to minimize cache line bouncing
*/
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

    alignas(64) std::atomic<bool> receiver_done;

    struct alignas(64) SenderSyncEntry {
        Self::Mutex mutex;
        Self::CV cv;
        SenderAction action;
    };
    alignas(64) Self::vector<SenderSyncEntry> sender_sync; // indexed by machine ID
};

////////////////////////// crawler worker threads //////////////////////////////////
struct ThreadArgs {
    int tid;
    const Config config;
    SharedState &shared_state;
};

inline void *workerThread(void *arg) {
    auto *state = reinterpret_cast<ThreadArgs *>(arg);
    auto tid = state->tid;
    auto config = state->config;
    auto &shared = state->shared_state;

    delete state;
    Crawler crawler;
    Self::string link;
    uint8_t dist;

    std::cerr << "[thread " << tid << "] started\n";

    while (true) {
        auto [q_num, data] = shared.selection_queues.getNext(tid);
        if (!data.has_value()) {
            // NOTE: this can be a race-condition
            // t1 and t2 both get nullopt
            // t1 acquires lock, sends a refill signal to main
            // main refills and resets, then releases the lock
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
                int remote_links = 0;
                for (const auto &link_to_explore : parser.links) {
                    auto link_data =
                        DiscoveredLink({static_cast<uint8_t>(dist + 1)}, link_to_explore.URL);
                    if (!shared.selection_queues.isLocal(link_data.getHostname())) {
                        // NOTE: we don't insert into bloom when its not a link we are going to
                        // crawl
                        shared.selection_queues.insertRemote(std::move(link_data));
                        remote_links++;
                        continue;
                    }
                    {
                        Self::LockGuard guard(shared.frontier_bloom_mutex);
                        if (shared.frontier_bloom_filter.contains(link_to_explore.URL)) {
                            bloom_hits++;
                            continue;
                        }
                        shared.frontier_bloom_filter.insert(link_to_explore.URL);
                    }
                    shared.frontier_store.insert(link_data, link_data.getLinkTier());
                    new_links++;
                }
                std::cerr << "[thread " << tid << "] potential new_links=" << new_links
                          << " bloom_hits=" << bloom_hits << " remote=" << remote_links << "\n";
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

/////////////////////////////////////END////////////////////////////////////////////

///////////////// listening & handler threads from peers ///////////////////////////

static bool recvAll(int fd, char *buf, size_t len) {
    size_t size = 0;
    while (size < len) {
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
    FrontierStore &frontier_store;
    std::atomic<bool> &receiver_done;
};

struct PeerHandlerArgs {
    int peer_fd;
    FrontierStore &frontier_store;
};

inline void *peerHandlerThread(void *arg) {
    auto *args = reinterpret_cast<PeerHandlerArgs *>(arg);
    int peer_fd = args->peer_fd;
    FrontierStore &frontier_store = args->frontier_store;
    delete args;

    char buf[2048];
    uint16_t count;
    if (!recvAll(peer_fd, reinterpret_cast<char *>(&count), sizeof(count))) {
        close(peer_fd);
        return nullptr;
    }
    std::cerr << "[peer_handler] expecting " << count << " links\n";
    uint16_t received = 0;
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
        frontier_store.insert(link, link.getLinkTier());
        ++received;
    }
    std::cerr << "[peer_handler] done: inserted " << received << "/" << count << " links\n";
    close(peer_fd);
    return nullptr;
}

inline void *receiverThread(void *arg) {
    auto *args = reinterpret_cast<ReceiverArgs *>(arg);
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

        auto *handler_args = new PeerHandlerArgs{peer_fd, args->frontier_store};
        pthread_t tid;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&tid, &attr, peerHandlerThread, handler_args) != 0) {
            std::cerr << "[receiver] failed to spawn handler thread\n";
            close(peer_fd);
            delete handler_args;
        }
        pthread_attr_destroy(&attr);
    }
    std::cerr << "[receiver] exiting\n";
    return nullptr;
}

/////////////////////////////////////END////////////////////////////////////////////

///////////////////// thread to send to peer machines //////////////////////////////

struct PeerHost {
    Self::string host;
    uint16_t port;
};

struct SenderArgs {
    int target;
    PeerHost peer;
    SharedState &shared_state;
};

static bool tryDrainRemoteBucket(SelectionQueues &queues, int target, const PeerHost &peer) {
    // check if we have anything to send
    if (queues.remoteBucketSize(target) == 0) {
        return false;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *res = nullptr;
    if (getaddrinfo(peer.host.cstr(), Self::to_string(peer.port).cstr(), &hints, &res) != 0 ||
        res == nullptr) {
        return false;
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        freeaddrinfo(res);
        return false;
    }
    if (connect(fd, res->ai_addr, res->ai_addrlen) == 0) {
        queues.drainAndSend(target, fd);
    }
    close(fd);
    freeaddrinfo(res);
    return true;
}

// persistent sender thread: waits for wakeup signal, then connects and drains remote bucket
inline void *senderThread(void *arg) {
    auto *args = reinterpret_cast<SenderArgs *>(arg);
    const auto target = args->target;
    const auto peer = args->peer;
    auto &selection_queues = args->shared_state.selection_queues;
    auto &sync_entry = args->shared_state.sender_sync[target];
    delete args;

    std::cerr << "[sender " << target << "] started\n";
    Self::LockGuard guard(sync_entry.mutex);
    while (sync_entry.action != SenderAction::Exit) {
        while (sync_entry.action == SenderAction::Wait) {
            sync_entry.cv.wait(sync_entry.mutex);
        }
        if (sync_entry.action == SenderAction::Exit) {
            break;
        }
        // reset own signal
        sync_entry.action = SenderAction::Wait;
        guard.unlock();
        tryDrainRemoteBucket(selection_queues, target, peer);
        guard.lock();
    }

    std::cerr << "[sender " << target << "] exiting\n";
    return nullptr;
}