#include "BloomFilter.h"
#include "IPC.h"
#include "StringLib.h"
#include "checkpoint_manager.h"
#include "config.h"
#include "connection_cache.h"
#include "dns_cache.h"
#include "epoll_crawler.h"
#include "frontier/frontier_store.h"
#include "helpers.h"
#include "hostname_penalty_cache.h"
#include "lock.h"
#include "lru_cache.h"
#include "robots_cache.h"
#include "selection_queues.h"
#include "smart_ptr.h"
#include "types.h"
#include "workers.h"
#include <arpa/inet.h>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <dirent.h>
#include <execinfo.h>
#include <iostream>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <unistd.h>

void signal_handler(int sig) {
    void *array[50];
    int size = backtrace(array, 50);
    char msg[64];
    int len = snprintf(msg, sizeof(msg), "\n=== SIGNAL %d ===\n", sig);
    write(STDERR_FILENO, msg, len);
    backtrace_symbols_fd(array, size, STDERR_FILENO);
    write(STDERR_FILENO, "=== END ===\n", 12);
    _exit(1);
}

using namespace std;
using namespace Self;

int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGSEGV, signal_handler);
    signal(SIGABRT, signal_handler);
    signal(SIGBUS, signal_handler);

    auto start = std::chrono::steady_clock::now();
    std::srand(std::time(0));

    cxxopts::Options options("Crawler", "Crawls the web and stores contents into files");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Working folder", cxxopts::value<std::string>())
        ("s,seed", "Seed list filepath", cxxopts::value<std::string>()->default_value(""))
        ("n,number", "Number of links total for this machine", cxxopts::value<uint32_t>())
        ("m,machine", "Machine number of this process", cxxopts::value<int>())
        ("b,banned", "List of banned domains", cxxopts::value<std::string>()->default_value(""))
        ("H,hosts", "Hosts file (host:port per line, line N = machine N)", cxxopts::value<std::string>()->default_value(""))
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }

    const auto working_folder = result["folder"].as<std::string>();
    const auto seed_list = result["seed"].as<std::string>();
    const auto total_num_links = result["number"].as<uint32_t>();
    const auto machine_id = result["machine"].as<int>();
    const auto banned_list = result["banned"].as<std::string>();
    const auto hosts_file = result["hosts"].as<std::string>();

    auto hosts = parseHostFile(hosts_file, machine_id);
    const int total_num_machines = hosts.empty() ? 1 : static_cast<int>(hosts[0].size());

    Config config(machine_id, total_num_machines, total_num_links, working_folder);
    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_DEBUG("MAX_LINKDATA_SCORE={}", MAX_LINKDATA_SCORE);
    SPDLOG_DEBUG("MAX_PRECRAWL_SCORE={}", MAX_PRECRAWL_SCORE);
    SPDLOG_DEBUG("MAX_POSTCRAWL_SCORE={}", MAX_POSTCRAWL_SCORE);

    config.print();

    // Handle rare case when we want a small index to test, we might create too many otherwise
    const auto num_threads = std::min(num_worker_threads, config.total_num_links);
    auto &store = FrontierStore::make(config.frontier_folder);
    SharedState state = {
        .frontier_store = store,
        .selection_queues = SelectionQueues(machine_id, total_num_machines, store),
        .frontier_bloom_mutex = {},
        .frontier_bloom_filter = Bloomfilter(
            config.total_num_links / (1 - expected_link_rejection_rate), bloom_filter_fp_rate),
        .checkpoint_manager = {config.working_folder, config},
        .result_queues = EPollCrawlResultQueues(),
        .ipc_results_queues = IPCResultQueues(config.ipc_queues),
        .host_penalty_cache = HostnamePenaltyCache(
            LRUCache<HostnamePenaltyCache::Entry>::max_cache_size / total_num_machines),
        .banned_domain_list = parseBanListFile(banned_list),
    };

    SharedEpollState epoll_state = {
        .connection_cache = ConnectionCache(LRUCache<ConnectionCache::Entry>::max_cache_size * 16),
        .dns_cache = DNSCache(LRUCache<ConnectionCache::Entry>::max_cache_size * 16),
        .robots_cache = RobotsCache(LRUCache<ConnectionCache::Entry>::max_cache_size * 16),
    };

    if (!seed_list.empty() && fileExists(seed_list.c_str())) {
        SPDLOG_INFO("[main] inserting seed list links from {}", seed_list);
        if (!insertSeedListLinks(seed_list, state.frontier_store, state.frontier_bloom_filter)) {
            SPDLOG_ERROR("[main] insertSeedListLinks failed");
            return 1;
        }
        SPDLOG_INFO("[main] insertSeedListLinks succeeded");
    }
    SPDLOG_INFO("[main] starting frontier store size: {}", state.frontier_store.size());
    SPDLOG_INFO("[main] calling refillSelectionQueues");

    const auto refillSelectionQueues = [&]() {
        auto batch = min(state.frontier_store.size(), num_per_batch);
        SPDLOG_INFO("[main] refilling selection queues, batch size={}", batch);
        if (batch == 0) {
            state.selection_queues.refillRemoteFromDisk();
            return false; // nothing in frontier store
        }
        static constexpr auto num_tiers = static_cast<int>(LinkTierList::Valid_Count);
        uint32_t distribution[num_tiers] = {};
        size_t available[num_tiers] = {};
        size_t remaining = batch;

        // use weighted distribution
        for (int i = 0; i < num_tiers; ++i) {
            const auto weighted = static_cast<size_t>(batch * tier_distribution[i]);
            available[i] = state.frontier_store.size(static_cast<LinkTierList>(i));
            const auto take = min(weighted, available[i]);
            distribution[i] = static_cast<uint32_t>(take);
            remaining -= take;
        }

        // distribute remaining budget in tier priority
        for (int i = 0; i < num_tiers && remaining > 0; ++i) {
            const auto space = available[i] - distribution[i];
            if (space == 0) {
                continue;
            }
            const auto take = min(space, remaining);
            distribution[i] += static_cast<uint32_t>(take);
            remaining -= take;
        }
        assert(remaining == 0);
        for (int i = 0; i < num_tiers; ++i) {
            for (int j = 0; j < distribution[i]; ++j) {
                auto data = state.frontier_store.get(static_cast<LinkTierList>(i));
                assert(data.has_value());
                assert(data->getLinkTier() != LinkTierList::Discard);
                SPDLOG_DEBUG("[main] [{}]: tier={} score={}", data.value().link.cstr(),
                             toString(data.value().getLinkTier()).cstr(), data.value().score());
                state.selection_queues.insert(std::move(data.value()));
            }
        }
        state.selection_queues.refillRemoteFromDisk();
        SPDLOG_INFO("[main] refill complete");
        return true;
    };

    bool refill_result = refillSelectionQueues();
    SPDLOG_INFO("[main] refillSelectionQueues returned {}", refill_result);

    int refill_fd = eventfd(0, EFD_CLOEXEC);
    int shutdown_fd = eventfd(0, EFD_CLOEXEC);
    alignas(L1CacheSize) std::atomic<bool> refill_flag(false);

    Self::UniquePtr<EpollCrawler> crawlers[num_epoll_threads];
    for (int i = 0; i < num_epoll_threads; ++i) {
        crawlers[i] =
            Self::UniquePtr<EpollCrawler>::make(i, state, epoll_state, refill_fd, refill_flag);
    }

    // spawn epoll threads
    pthread_t epoll_tids[num_epoll_threads];
    for (int i = 0; i < num_epoll_threads; ++i) {
        if (pthread_create(
                &epoll_tids[i], nullptr,
                +[](void *arg) -> void * {
                    static_cast<EpollCrawler *>(arg)->run();
                    return nullptr;
                },
                crawlers[i].get())) {
            SPDLOG_ERROR("[main] failed to spawn epoll crawler thread {}", i);
            return 1;
        }
    }

    // spawn worker threads
    pthread_t worker_tids[num_threads];
    for (int i = 0; i < num_threads; ++i) {
        auto *args = new ThreadArgs{
            .tid = i,
            .config = config,
            .shared_state = state,
            .robots = epoll_state.robots_cache,
            .shutdown_fd = shutdown_fd,
        };
        if (pthread_create(&worker_tids[i], nullptr, workerThread, args)) {
            SPDLOG_ERROR("[main] failed to spawn worker thread {}", i);
            return 1;
        }
    }

    // spawn epoll IPC threads, and workers if needed
    pthread_t ipc_tids[num_epoll_threads];
    Self::UniquePtr<IPCWorker> ipc_threads[num_ipc_threads];
    pthread_t ipc_worker_tids[num_ipc_worker_threads];

    if (total_num_machines > 1) {
        for (int i = 0; i < num_ipc_threads; ++i) {
            ipc_threads[i] =
                Self::UniquePtr<IPCWorker>::make(machine_id, std::move(hosts[i]), state);
            if (pthread_create(
                    &ipc_tids[i], nullptr,
                    +[](void *arg) -> void * {
                        static_cast<IPCWorker *>(arg)->run();
                        return nullptr;
                    },
                    ipc_threads[i].get())) {
                SPDLOG_ERROR("[main] failed to spawn IPC thread");
                return -1;
            }
        }

        for (int i = 0; i < num_ipc_worker_threads; ++i) {
            auto *args = new IPCThreadArgs{
                .tid = i,
                .config = config,
                .shared_state = state,
                .shutdown_fd = shutdown_fd,
            };
            if (pthread_create(&ipc_worker_tids[i], nullptr, ipcWorkerThread, args)) {
                SPDLOG_ERROR("[main] failed to spawn ipc worker thread {}", i);
                return 1;
            }
        }
    }

    int signal_epoll = epoll_create1(EPOLL_CLOEXEC);
    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = refill_fd;
    epoll_ctl(signal_epoll, EPOLL_CTL_ADD, refill_fd, &ev);
    ev.data.fd = shutdown_fd;
    epoll_ctl(signal_epoll, EPOLL_CTL_ADD, shutdown_fd, &ev);

    epoll_event fired[2];
    SPDLOG_INFO("[main] all threads spawned, entering wait loop");

    // sleep 15s and hope reqeusts come back in time
    usleep(15000);
    while (true) {
        int n = epoll_wait(signal_epoll, fired, 2, -1);
        bool should_shutdown = false;
        bool should_refill = false;
        for (int i = 0; i < n; ++i) {
            uint64_t val;
            read(fired[i].data.fd, &val, sizeof(val));
            if (fired[i].data.fd == shutdown_fd) {
                should_shutdown = true;
            } else {
                should_refill = true;
            }
        }
        if (should_shutdown) {
            break;
        }
        if (should_refill) {
            SPDLOG_INFO("[main] received refill signal");
            bool refill_succeeded = false;
            for (int i = 0; i < max_refill_retries; ++i) {
                if (refillSelectionQueues()) {
                    refill_succeeded = true;
                    break;
                } else {
                    usleep(retry_delay_ms * 1000);
                }
            }
            if (!refill_succeeded) {
                SPDLOG_INFO("[main] refill failed, stopping");
                uint64_t val = 1;
                write(shutdown_fd, &val, sizeof(val));
                break;
            }
            refill_flag.store(false, std::memory_order_release);
            for (int i = 0; i < num_epoll_threads; ++i) {
                crawlers[i]->wake();
            }
        }
    }

    close(signal_epoll);

    // stop and join epoll crawlers
    for (int i = 0; i < num_epoll_threads; ++i) {
        crawlers[i]->stop();
    }
    for (int i = 0; i < num_epoll_threads; ++i) {
        pthread_join(epoll_tids[i], nullptr);
    }

    close(refill_fd);
    close(shutdown_fd);
    SPDLOG_INFO("[main] EPoll crawler threads joined");

    // then ipcs
    if (total_num_machines > 1) {
        for (int i = 0; i < num_ipc_threads; ++i) {
            ipc_threads[i]->stop();
        }
        for (int i = 0; i < num_ipc_threads; ++i) {
            pthread_join(ipc_tids[i], nullptr);
        }
        SPDLOG_INFO("[main] IPC threads joined");
    }

    // signal and join workers
    for (int i = 0; i < num_threads; ++i) {
        Self::LockGuard guard(state.result_queues.queues[i].mutex);
        state.result_queues.queues[i].stopped = true;
        state.result_queues.queues[i].cv.broadcast();
    }
    for (int i = 0; i < num_threads; ++i) {
        pthread_join(worker_tids[i], nullptr);
    }

    for (int i = 0; i < num_ipc_worker_threads; ++i) {
        Self::LockGuard guard(state.ipc_results_queues.queues[i].mutex);
        state.ipc_results_queues.queues[i].stopped = true;
        state.ipc_results_queues.queues[i].cv.broadcast();
    }
    for (int i = 0; i < num_ipc_worker_threads; ++i) {
        pthread_join(ipc_worker_tids[i], nullptr);
    }

    SPDLOG_INFO("[main] Worker threads joined");

    state.checkpoint_manager.save();

    //////// graceful shutdown /////////
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();

    SPDLOG_INFO("[main] Done, took: {}s", elapsed / 1000.0);
    state.checkpoint_manager.printStats();

    return 0;
}