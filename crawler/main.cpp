#include "BloomFilter.h"
#include "StringLib.h"
#include "checkpoint_manager.h"
#include "config.h"
#include "epoll_crawler.h"
#include "frontier/frontier_store.h"
#include "helpers.h"
#include "lock.h"
#include "selection_queues.h"
#include "types.h"
#include "workers.h"
#include <arpa/inet.h>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <dirent.h>
#include <iostream>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>

using namespace std;
using namespace Self;

int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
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
    const auto hosts_file = result["hosts"].as<std::string>();

    auto hosts = parseHostFile(hosts_file, machine_id);
    const int total_num_machines = hosts.empty() ? 1 : static_cast<int>(hosts.size());
    assert(num_selection_queues % total_num_machines == 0);

    Config config(machine_id, total_num_machines, total_num_links, working_folder);
    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);

    config.print();

    // Handle rare case when we want a small index to test, we might create too many otherwise
    const auto num_threads = std::min(num_worker_threads, config.total_num_links);

    SharedState state = {
        .frontier_store = FrontierStore::make(config.frontier_folder),
        .selection_queues = SelectionQueues(machine_id, total_num_machines),
        .frontier_bloom_mutex = {},
        .frontier_bloom_filter = Bloomfilter(config.total_num_links * 2, bloom_filter_fp_rate),
        .checkpoint_manager = {config.working_folder, config},
        .result_queue = EPollCrawlResultQueue(),
    };

    if (!seed_list.empty() && fileExists(seed_list.c_str())) {
        if (!insertSeedListLinks(seed_list, state.frontier_store, state.frontier_bloom_filter)) {
            return 1;
        }
    }
    SPDLOG_INFO("[main] starting frontier store size: {}", state.frontier_store.size());

    const auto refillSelectionQueues = [&]() {
        auto batch = min(state.frontier_store.size(), num_per_batch);
        SPDLOG_INFO("[main] refilling selection queues, batch size={}", batch);
        if (batch == 0) {
            return false; // nothing in frontier store
        }
        for (uint64_t j = 0; j < batch; ++j) {
            auto data =
                state.frontier_store.get(generateRandomTier()); // TODO: this might be inefficient
                                                                // if there are not enough links
            if (!data.has_value()) {
                continue;
            }
            state.selection_queues.insert(std::move(data.value()));
        }
        SPDLOG_INFO("[main] refill complete");
        return true;
    };

    // refill and spawn crawler threads
    refillSelectionQueues();
    auto crawler = EpollCrawler(state.selection_queues, state.result_queue);
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);

    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(0, &cpuset); // pin to core 0
    pthread_attr_setaffinity_np(&attr, sizeof(cpuset), &cpuset);

    pthread_create(
        &tid, &attr,
        [](void *arg) -> void * {
            static_cast<EpollCrawler *>(arg)->run();
            return nullptr;
        },
        &crawler);

    pthread_attr_destroy(&attr);
    // spawn worker threads
    pthread_t worker_tids[num_threads];
    for (int i = 0; i < num_threads; ++i) {
        auto *args = new ThreadArgs{
            .tid = i,
            .config = config,
            .shared_state = state,
            .crawler = crawler,
        };
        pthread_create(&worker_tids[i], nullptr, workerThread, args);
    }

    SPDLOG_INFO("[main] all threads spawned, entering wait loop");
    while (true) {
        auto signal = crawler.wait();
        if (signal == CrawlerSignal::Shutdown) {
            break;
        }
        SPDLOG_INFO("[main] received Refill signal");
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
            crawler.stop();
            break;
        }
        crawler.refillDone();
        crawler.wake();
    }

    // join epoll crawler
    pthread_join(tid, nullptr);

    {
        Self::LockGuard guard(state.result_queue.mutex);
        state.result_queue.stopped = true;
        state.result_queue.cv.broadcast();
    }

    // join workers
    for (int i = 0; i < num_threads; ++i) {
        pthread_join(worker_tids[i], nullptr);
    }

    state.checkpoint_manager.save();

    //////// graceful shutdown /////////
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();

    SPDLOG_INFO("[main] done, took: {}s", elapsed / 1000.0);
    state.checkpoint_manager.printStats();

    return 0;
}