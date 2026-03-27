#include "BloomFilter.h"
#include "StringLib.h"
#include "checkpoint_manager.h"
#include "config.h"
#include "frontier_store.h"
#include "helpers.h"
#include "lock.h"
#include "selection_queues.h"
#include "signals.h"
#include "timer_thread.h"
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
#include <iostream>
#include <netdb.h>
#include <netinet/in.h>
#include <optional>
#include <poll.h>
#include <sys/socket.h>

using namespace std;
using namespace Self;

int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    auto start = std::chrono::steady_clock::now();
    std::srand(std::time(0));

    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Working folder", cxxopts::value<std::string>())
        ("s,seed", "Seed list filepath", cxxopts::value<std::string>()->default_value(""))
        ("n,number", "Number of links per index chunk", cxxopts::value<uint32_t>())
        ("c,chunks", "Number of index chunks to make", cxxopts::value<uint16_t>())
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
    const auto num_links_per_chunk = result["number"].as<uint32_t>();
    const auto num_chunks = result["chunks"].as<uint16_t>();
    const auto machine_id = result["machine"].as<int>();
    const auto hosts_file = result["hosts"].as<std::string>();

    Self::vector<PeerHost> hosts;
    if (!hosts_file.empty()) {
        FILE *f = fopen(hosts_file.c_str(), "r");
        if (!f) {
            cerr << "[main] failed to open hosts file: " << hosts_file << "\n";
            return 1;
        }
        constexpr auto buffer_size = 256;
        Self::string s(buffer_size);
        while (fgets(s.data(), sizeof(char) * buffer_size, f)) {
            const size_t colon = s.find(':');
            if (colon == Self::string::npos) {
                continue;
            }
            hosts.pushBack(
                {s.substr(0, colon), static_cast<uint16_t>(std::atoi(s.substr(colon + 1).cstr()))});
        }
        fclose(f);
        if (hosts.empty()) {
            cerr << "[main] hosts file is empty or malformed\n";
            return 1;
        }
        if (machine_id < 0 || machine_id >= static_cast<int>(hosts.size())) {
            cerr << "[main] machine_id=" << machine_id << " out of range for " << hosts.size()
                 << " hosts\n";
            return 1;
        }
    }
    const int total_num_machines = hosts.empty() ? 1 : static_cast<int>(hosts.size());
    assert(num_queues % total_num_machines == 0);

    Config config(machine_id, total_num_machines, num_links_per_chunk * num_chunks,
                  num_links_per_chunk, num_chunks, working_folder);

    cerr << "[main] config: total_links=" << config.total_num_links
         << " links_per_chunk=" << config.num_links_per_chunk << " chunks=" << config.num_chunks
         << " machine=" << config.machine_id << " total_machines=" << config.total_num_machines
         << "\n";

    // handle rare case when we want a small index to test, we might create too many otherwise
    const auto iters = std::min(MAX_THREADS, config.total_num_links);

    SharedState state = {
        .frontier_store = FrontierStore::make(working_folder),
        .selection_queues = SelectionQueues(machine_id, total_num_machines),
        .signal_mutex = {},
        .signal = MainThreadSignal::None,
        .signal_cv = {},
        .refill_done_cv = {},
        .frontier_bloom_mutex = {},
        .frontier_bloom_filter = Bloomfilter(config.total_num_links, bloom_filter_fp_rate),
        .checkpoint_manager = {working_folder, config, static_cast<int>(iters)},
        .receiver_done = std::atomic<bool>{false},
        .sender_sync = {},
    };
    state.sender_sync.resize(total_num_machines);

    if (seed_list.empty() || !fileExists(seed_list.c_str())) {
        cerr << "[main] no valid seed provided, resuming from existing frontier\n";
    } else {
        cerr << "[main] seed provided, populating frontier store\n";
        if (!insertSeedListLinks(seed_list, state.frontier_store, state.frontier_bloom_filter)) {
            cerr << "[main] failed to insert seed list, exiting...\n";
            return 1;
        }
    }

    cerr << "[main] frontier_store size: " << state.frontier_store.size() << "\n";

    // Bind and listen for incoming URL batches from peer machines
    int listen_fd = -1;
    pthread_t recv_thread;
    ReceiverArgs recv_args{-1, state.frontier_store, state.receiver_done};
    if (total_num_machines > 1) {
        listen_fd = socket(AF_INET, SOCK_STREAM, 0);
        int opt = 1;
        if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) != 0) {
            cerr << "[main] setsockopt SO_REUSEADDR failed\n";
            return 1;
        }
        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(hosts[machine_id].port);
        if (bind(listen_fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
            listen(listen_fd, 32) != 0) {
            cerr << "[main] failed to bind/listen on port " << hosts[machine_id].port << "\n";
            return 1;
        }
        recv_args.listen_fd = listen_fd;
        pthread_create(&recv_thread, nullptr, receiverThread, &recv_args);
        cerr << "[main] receiver thread started on port " << hosts[machine_id].port << "\n";
    }

    // Spawn persistent sender threads (one per remote machine)
    pthread_t sender_threads[total_num_machines];
    if (total_num_machines > 1) {
        for (int i = 0; i < total_num_machines; ++i) {
            if (i == machine_id) {
                continue;
            }
            auto *args = new SenderArgs{i, hosts[i], state};
            if (pthread_create(&sender_threads[i], nullptr, senderThread, args) != 0) {
                cerr << "[main] failed to spawn sender thread for machine=" << i << "\n";
                delete args;
                return 1;
            }
        }
        cerr << "[main] sender threads started for " << (total_num_machines - 1)
             << " remote machine(s)\n";
    }

    // spawn timer thread that triggers sending to remote buckets
    const auto triggerRemoteBuckets = [&]() {
        for (int i = 0; i < total_num_machines; ++i) {
            if (i == machine_id) {
                continue;
            }
            auto &sync_entry = state.sender_sync[i];
            {
                Self::LockGuard guard(sync_entry.mutex);
                sync_entry.action = SenderAction::Send;
            }
            sync_entry.cv.signal();
        }
    };
    using TriggerFunc = decltype(triggerRemoteBuckets);
    auto timer_args = TimerThreadArgs<TriggerFunc>{
        .retry_delay_ms = 5000,
        .shutdown_signal = false,
        .callback = &triggerRemoteBuckets,
    };

    pthread_t timer_thread;
    if (total_num_machines > 1) {
        if (pthread_create(&timer_thread, nullptr, timerThread<TriggerFunc>, &timer_args) != 0) {
            cerr << "[main] failed to spawn timer thread\n";
            return 1;
        }
    }

    const auto refillSelectionQueues = [&]() {
        cerr << "[main] refilling selection queues from frontier store (size="
             << state.frontier_store.size() << ")\n";
        auto batch = min(state.frontier_store.size(), num_per_batch);
        cerr << "[main] batch size=" << batch << "\n";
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
        cerr << "[main] refill complete\n";
        return true;
    };

    refillSelectionQueues();

    cerr << "[main] initial refill done, spawning " << MAX_THREADS << " threads\n";

    pthread_t worker_threads[MAX_THREADS];

    for (uint8_t i = 0; i < iters; ++i) {
        auto *args = new ThreadArgs(i, config, state);
        pthread_create(worker_threads + i, NULL, workerThread, args);
        cerr << "[main] spawned thread " << (int)i << "\n";
    }

    cerr << "[main] all threads spawned, entering wait loop\n";

    while (true) {
        Self::LockGuard guard(state.signal_mutex);
        while (state.signal == MainThreadSignal::None) {
            state.signal_cv.wait(state.signal_mutex);
        }
        if (state.signal == MainThreadSignal::Done) {
            cerr << "[main] received Done signal, exiting loop\n";
            break;
        }
        cerr << "[main] received Refill signal\n";
        bool refill_succeeded = false;
        for (int i = 0; i < max_refill_retries; ++i) {
            if (refillSelectionQueues()) {
                state.signal = MainThreadSignal::None;
                guard.unlock(); // NOTE: its ok to unlock since our guard tracks it
                state.refill_done_cv.broadcast();
                refill_succeeded = true;
                break;
            } else {
                guard.unlock();
                usleep(retry_delay_ms * 1000);
                guard.lock();
            }
        }
        if (!refill_succeeded) {
            state.signal = MainThreadSignal::Empty;
            state.refill_done_cv.broadcast();
            state.checkpoint_manager.forceSave(); // save whatever work has been done so far
            break;
        }
    }

    cerr << "[main] joining threads\n";
    for (uint8_t i = 0; i < iters; ++i) {
        pthread_join(worker_threads[i], NULL);
        cerr << "[main] joined thread " << (int)i << "\n";
    }

    if (listen_fd >= 0) {
        state.receiver_done.store(true, std::memory_order_release);
        shutdown(listen_fd, SHUT_RDWR);
        pthread_join(recv_thread, nullptr);
        close(listen_fd);
        cerr << "[main] receiver thread joined\n";
    }

    // Shutdown timer thread
    if (total_num_machines > 1) {
        timer_args.shutdown_signal.store(true, std::memory_order_release);
        pthread_join(timer_thread, nullptr);
        cerr << "[main] timer thread joined\n";
    }

    // Shutdown sender threads
    if (total_num_machines > 1) {
        for (int i = 0; i < total_num_machines; ++i) {
            if (i == machine_id) {
                continue;
            }
            auto &sync_entry = state.sender_sync[i];
            {
                Self::LockGuard guard(sync_entry.mutex);
                sync_entry.action = SenderAction::Exit;
            }
            sync_entry.cv.signal();
        }
        for (int i = 0; i < total_num_machines; ++i) {
            if (i == machine_id) {
                continue;
            }
            pthread_join(sender_threads[i], nullptr);
            cerr << "[main] sender thread " << i << " joined\n";
        }
    }

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();

    cerr << "[main] done, took: " << elapsed / 1000.0 << "s\n";
    state.checkpoint_manager.printStats(cerr);

    return 0;
}