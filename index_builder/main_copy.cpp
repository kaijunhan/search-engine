#include "disk_queue_viewer.h"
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
#include <spdlog/spdlog.h>
#include <string>
#include <sys/socket.h>

using namespace std;
using namespace Self;

#define num_index_threads 16

int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    auto start = std::chrono::steady_clock::now();
    std::srand(std::time(0));

    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("r,read", "Read folder storing documents", cxxopts::value<std::string>())
        ("w,write", "Write folder to store index chunks", cxxopts::value<std::string>())
        ("n,number", "Number of links per index chunk", cxxopts::value<uint32_t>())
        ("c,chunks", "Number of index chunks to make", cxxopts::value<uint16_t>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }

    const auto read_folder = result["read"].as<std::string>();
    const auto write_folder = result["write"].as<std::string>();
    const auto num_links_per_chunk = result["number"].as<uint32_t>();
    const auto num_chunks = result["chunks"].as<uint16_t>();

    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);

    // Handle rare case when we want a small index to test, we might create too many otherwise
    const auto num_threads = num_index_threads;
    // no. links is either hardcoded;
    // or no. of cores (use num_index_threads)

    /**
     *  thread: get a page from the file to index (reading disk_queue_viewer) - building the data
     structures that it needs to keep track for the index
     *  per bucket (x4-5):
     *  std::atomic<uint32_t> next_filenum = 0; auto index = next_filenum.fetch_add(1,
std::m_o_release)
    *    DiskQueueViewer<ParsedHTMLDataView> viewer(getfilename(index));
    * auto next_page = viewer.next();
    * cm.insert(next_page); // this is thread-safe
     *  when there is a write to disk for any index chunk, you record file numbers that you've read?
     *  crash
     * thread 1,3,5,7,8 -> does a write
     * thread 2,4,6,9,12
  *
tierS: 5 6 3 2
tierA: 6 6 4 3
       5 6 3 2

    file no. inside a bucket - 1   2   3   4   5   6
    thread 1 has read and built the index (by build = write finished) 2,3,5
    crash
    restart from 1?
    // txn - thread 1 would not be able to write
    fecth_add(next_filenum) -> we
    // have a set of file nums that we've written
    // each thread can check the set before you read

    read_folder
        num buckets x folders
            file1
            file2 - represents a collection of n pages
            file3
            ...

    write_folder
        S_tier/
            0/ - represent an index chunk
                anchor, regular_dict, links
            1/
            2/
            3/
        A_tier/

    data.getTier();
    reader thread - reading from a bucket - this is a mix of tiers - sending a parsedHtmlDataView
    8 readers -> send to respective tier queue -> 5 writers
                    ^ go to correct tier

[S] <- ParsedHtmlDataView Object?
[A] <-
[B]
[C]
[D]

mmap is thread-safe but theres races

    checkpoint manager is receiving this view
    you will have to send the link to its appropriate tier -
    writer thread
     */

    SharedState state = {
        // .frontier_store = FrontierStore::make(config.frontier_folder),
        // .selection_queues = SelectionQueues(machine_id, total_num_machines),
        .signal_mutex = {},
        .signal = MainThreadSignal::None,
        .signal_cv = {},
        // .refill_done_cv = {},
        // .frontier_bloom_mutex = {},
        // .frontier_bloom_filter = Bloomfilter(config.total_num_links * 2,
        // bloom_filter_fp_rate),
        // .checkpoint_manager = {config.index_folder, config},
        // .receiver_done = std::atomic<bool>{false},
        // .sender_sync = {static_cast<size_t>(total_num_machines)},
    };

    // if (!seed_list.empty() && fileExists(seed_list.c_str())) {
    //     if (!insertSeedListLinks(seed_list, state.frontier_store,
    state.frontier_bloom_filter)) {
        //         return 1;
        //     }
        // }
        // SPDLOG_INFO("[main] starting frontier store size: {}", state.frontier_store.size());

        // // Bind and listen for incoming URL batches from peer machines
        // int listen_fd = -1;
        // pthread_t recv_thread;
        // ReceiverArgs recv_args{-1, state.frontier_store, state.receiver_done};
        // if (total_num_machines > 1) {
        //     listen_fd = socket(AF_INET, SOCK_STREAM, 0);
        //     int opt = 1;
        //     if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) != 0) {
        //         SPDLOG_ERROR("[main] setsockopt SO_REUSEADDR failed");
        //         return 1;
        //     }
        //     struct sockaddr_in addr{};
        //     addr.sin_family = AF_INET;
        //     addr.sin_addr.s_addr = INADDR_ANY;
        //     addr.sin_port = htons(hosts[machine_id].port);
        //     if (::bind(listen_fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0
        ||
            //         listen(listen_fd, 32) != 0) {
            //         SPDLOG_ERROR("[main] failed to bind/listen on port {}",
            //         hosts[machine_id].port); return 1;
            //     }
            //     recv_args.listen_fd = listen_fd;
            //     pthread_create(&recv_thread, nullptr, receiverThread, &recv_args);
            //     SPDLOG_INFO("[main] receiver thread started on port {}", hosts[machine_id].port);
            // }

            // // Spawn persistent sender threads (one per remote machine)
            // pthread_t sender_threads[total_num_machines];
            // if (total_num_machines > 1) {
            //     for (int i = 0; i < total_num_machines; ++i) {
            //         if (i == machine_id) {
            //             continue;
            //         }
            //         auto *args = new SenderArgs{i, hosts[i], state};
            //         if (pthread_create(&sender_threads[i], nullptr, senderThread, args) != 0) {
            //             SPDLOG_ERROR("[main] failed to spawn sender thread for machine={}", i);
            //             delete args;
            //             return 1;
            //         }
            //     }
            //     SPDLOG_INFO("[main] spawned {} sender threads", total_num_machines - 1);
            // }

            // const auto refillSelectionQueues = [&]() {
            //     auto batch = min(state.frontier_store.size(), num_per_batch);
            //     SPDLOG_INFO("[main] refilling selection queues, batch size={}", batch);
            //     if (batch == 0) {
            //         return false; // nothing in frontier store
            //     }
            //     for (uint64_t j = 0; j < batch; ++j) {
            //         auto data =
            //             state.frontier_store.get(generateRandomTier()); // TODO: this might be
            inefficient
                //                                                             // if there are not
                //                                                             enough
                links
                    //         if (!data.has_value()) {
                    //             continue;
                    //         }
                    //         state.selection_queues.insert(std::move(data.value()));
                    //     }
                    //     SPDLOG_INFO("[main] refill complete");
                    //     return true;
                    // };

                    // // Refill and spawn crawler threads
                    // refillSelectionQueues();
                    // pthread_t crawler_threads[num_threads];
                    // for (int i = 0; i < num_threads; ++i) {
                    //     auto *args = new CrawlerThreadArgs(i, config, state);
                    //     pthread_create(crawler_threads + i, NULL, crawlerThread, args);
                    // }

                    // Make indexer threads for indexing
                    // TODO: modify workers.h and workers.cpp to support indexerThreads
                    pthread_t indexer_threads[num_threads];
        for (int i = 0; i < num_threads; ++i) {
            auto *args = new IndexerThreadArgs(i, config, state);
            pthread_create(crawler_threads + i, NULL, indexerThread, args);
        }

        // // Spawn timer thread that triggers senders
        // const auto triggerRemoteBuckets = [&]() {
        //     for (int i = 0; i < total_num_machines; ++i) {
        //         if (i == machine_id) {
        //             continue;
        //         }
        //         auto &sync_entry = state.sender_sync[i];
        //         {
        //             Self::LockGuard guard(sync_entry.mutex);
        //             if (sync_entry.timer.ready()) {
        //                 sync_entry.action = SenderAction::Send;
        //                 sync_entry.cv.signal();
        //             }
        //         }
        //     }
        // };
        // using TriggerFunc = decltype(triggerRemoteBuckets);
        // auto timer_args = TimerThreadArgs<TriggerFunc>{
        //     .retry_delay_ms = 5000,
        //     .shutdown_signal = false,
        //     .callback = &triggerRemoteBuckets,
        // };
        // pthread_t timer_thread;
        // if (total_num_machines > 1) {
        //     if (pthread_create(&timer_thread, nullptr, timerThread<TriggerFunc>, &timer_args) !=
        // 0) {
        //         SPDLOG_ERROR("[main] failed to spawn timer thread");
        //         return 1;
        //     }
        // }

        /*
            lock first, memory map, then spawn threads
            how to end threads? -> when all threads can no longer pull from disk queue they end
            themselves
        */
        SPDLOG_INFO("[main] all threads spawned, entering wait loop");
        while (true) {
            Self::LockGuard guard(state.signal_mutex);
            while (state.signal == MainThreadSignal::None) {
                state.signal_cv.wait(state.signal_mutex);
            }
            if (state.signal == MainThreadSignal::Done) {
                SPDLOG_INFO("[main] received Done signal, exiting loop");
                state.refill_done_cv.broadcast(); // wake up any pending refill signals
                break;
            }
            // SPDLOG_INFO("[main] received Refill signal");
            // bool refill_succeeded = false;
            // for (int i = 0; i < max_refill_retries; ++i) {
            //     if (refillSelectionQueues()) {
            //         state.signal = MainThreadSignal::None;
            //         guard.unlock(); // NOTE: its ok to unlock since our guard tracks it
            //         state.refill_done_cv.broadcast();
            //         refill_succeeded = true;
            //         break;
            //     } else {
            //         guard.unlock();
            //         usleep(retry_delay_ms * 1000);
            //         guard.lock();
            //     }
            // }
            // if (!refill_succeeded) {
            //     state.signal = MainThreadSignal::Empty;
            //     state.refill_done_cv.broadcast();
            //     break;
            // }
        }

        //////// graceful shutdown /////////

        // Shutdown crawler threads
        assert(state.signal == MainThreadSignal::Done || state.signal == MainThreadSignal::Empty);
        for (int i = 0; i < num_threads; ++i) {
            pthread_join(crawler_threads[i], NULL);
            SPDLOG_INFO("[main] crawler thread {} joined", i);
        }

        // Shutdown timer thread
        if (total_num_machines > 1) {
            timer_args.shutdown_signal.store(true, std::memory_order_release);
            pthread_join(timer_thread, nullptr);
            SPDLOG_INFO("[main] timer thread joined");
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
                SPDLOG_INFO("[main] sender thread {} joined", i);
            }
        }

        // Shutdown listener threads
        if (listen_fd >= 0) {
            state.receiver_done.store(true, std::memory_order_release);
            shutdown(listen_fd, SHUT_RDWR);
            pthread_join(recv_thread, nullptr);
            close(listen_fd);
            SPDLOG_INFO("[main] receiver thread joined");
        }

        // save whatever extra work has been done so far
        state.checkpoint_manager.forceSave(force_save_percentage);

        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();

        SPDLOG_INFO("[main] done, took: {}s", elapsed / 1000.0);
        state.checkpoint_manager.printStats();

        return 0;
    }
}
}
