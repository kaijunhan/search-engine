#include "BloomFilter.h"
#include "HtmlParser.h"
#include "StringLib.h"
#include "crawler.h"
#include "frontier_store.h"
#include "indexer.h"
#include "lock.h"
#include "types.h"
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <iostream>
#include <optional>

using namespace std;
using namespace Self;

constexpr uint64_t MAX_THREADS = 32;
constexpr uint8_t max_seed_dist_depth = 255; // TODO: adjust to a better seed dist
constexpr auto num_queues = 512;
constexpr size_t num_per_batch = 8192;
constexpr double bloom_filter_fp_rate = 0.05;
constexpr int max_refill_retries = 3;
constexpr int retry_delay_ms = 5000;

class SelectionQueues {
  public:
    struct Result {
        int index;
        std::optional<DiscoveredLink> data;
    };

    SelectionQueues() {
        for (int i = 0; i < MAX_THREADS; ++i) {
            local_indices[i].index.store(i * thread_range, std::memory_order_relaxed);
        }
    }

    void insert(DiscoveredLink &&str) {
        auto h = hash(str);
        Self::LockGuard guard(buckets[h].mut);
        buckets[h].queue.push(std::move(str));
    }

    Result getNext(int thread_id) {
        const int start = thread_id * thread_range;
        const int end = start + thread_range;

        // try high affinity queues first
        for (int i = 0; i < thread_range; ++i) {
            const int target = fetchIncrMod(local_indices[thread_id].index, thread_range, start);
            if (buckets[target].mut.tryLock()) {
                Self::LockGuard guard(buckets[target].mut, Self::LockGuard::Adopt);
                if (buckets[target].queue.size() > 0) {
                    return {target, buckets[target].queue.pull()};
                }
            }
        }

        // work steal since high affinity queues empty
        // we steal from only immediate neighbor -> prevents too many threads stealing from the
        // same queue which hits a specific domain hard
        // NOTE: a full sweep work steal was attempted but it caused a DOS on a site
        for (int i = 0; i < thread_range; ++i) {
            int target = (end + i) % num_queues;
            if (buckets[target].mut.tryLock()) {
                Self::LockGuard guard(buckets[target].mut, Self::LockGuard::Adopt);
                if (buckets[target].queue.size() > 0) {
                    return {target, buckets[target].queue.pull()};
                }
            }
        }

        return {-1, std::nullopt};
    }

  private:
    struct alignas(64) PaddedAtomic {
        std::atomic<int> index;
    };
    PaddedAtomic local_indices[MAX_THREADS];
    struct alignas(64) QueueBucket {
        Self::Mutex mut;
        CircularBuffer<DiscoveredLink> queue;
    } buckets[num_queues];
    static constexpr int thread_range = num_queues / MAX_THREADS;
    static_assert(num_queues % MAX_THREADS == 0);

    uint32_t hash(const DiscoveredLink &data) { return strHash(data.getHostname()) % num_queues; }

    static int fetchIncrMod(std::atomic<int> &num, const int range, const int offset) {
        auto old_val = num.load(std::memory_order_relaxed);
        int new_val;
        do {
            // Cycle within [offset, offset + range)
            int relative = (old_val - offset);
            new_val = offset + ((relative + 1) % range);
        } while (!num.compare_exchange_weak(old_val, new_val, std::memory_order_release,
                                            std::memory_order_relaxed));
        return old_val;
    }
};

enum class MainThreadSignal { None, Refill, Done, Empty };
enum class WorkerAction { Continue, Exit, ExitAndSignalDone };

struct Config {
    const int machine_id;
    const int total_num_machines;
    const uint64_t total_num_links;
    const uint32_t num_links_per_chunk;
    const uint16_t num_chunks;
    const Self::string working_folder;
    const Self::string index_folder;
    const Self::string filter_folder;
    inline static const Self::string index_subfolder = "index";
    inline static const Self::string bloom_filter_subfolder = "filter";

    Config(int machine_id, int total_num_machines, uint64_t total_num_links,
           uint32_t num_links_per_chunk, uint16_t num_chunks, const Self::string &working_folder)
        : machine_id(machine_id), total_num_machines(total_num_machines),
          total_num_links(total_num_links), num_links_per_chunk(num_links_per_chunk),
          num_chunks(num_chunks), working_folder(working_folder),
          index_folder(working_folder + "/" + index_subfolder),
          filter_folder(working_folder + "/" + bloom_filter_subfolder) {
        struct stat st;
        if (stat(this->working_folder.cstr(), &st) != 0 || !S_ISDIR(st.st_mode)) {
            throw std::runtime_error(
                ("Working folder does not exist: " + this->working_folder).cstr());
        }
        const auto ensureDirExists = [](const Self::string &path) {
            struct stat st;
            if (stat(path.cstr(), &st) != 0) {
                if (mkdir(path.cstr(), 0755) != 0) {
                    throw std::runtime_error(("Failed to create folder: " + path).cstr());
                }
            } else if (!S_ISDIR(st.st_mode)) {
                throw std::runtime_error(("Path exists but is not a directory: " + path).cstr());
            }
        };

        ensureDirExists(index_folder);
        ensureDirExists(filter_folder);
    }

    bool withinRange(int queue_index) const {
        const auto range = num_queues / total_num_machines;
        const auto index_start = machine_id * range;
        const auto index_end = index_start + range;
        return index_start <= queue_index && queue_index < index_end;
    }

    Self::string getIndexChunkFilepath(uint16_t n) const {
        char buf[8];
        snprintf(buf, sizeof(buf), "%03u", n);
        return index_folder + "/index_chunk" + buf + ".dat";
    }

    Self::string getBfCheckpointPath(uint16_t n) const {
        char buf[8];
        snprintf(buf, sizeof(buf), "%03u", n);
        return filter_folder + "/bf_chunk" + buf + ".dat";
    }
};

/**
Owns all shared indexing state, used to checkpoint correctly with index and bloom_filter
*/
struct CheckpointManager {
    CheckpointManager(const Self::string &folder, const Config &cfg)
        : num_links_crawling(MAX_THREADS), num_links_crawled(0), chunk_num(0),
          main_bloom(cfg.total_num_links, bloom_filter_fp_rate),
          curr_bloom(cfg.total_num_links, bloom_filter_fp_rate), indexer(cfg.num_links_per_chunk),
          folder(folder), config(cfg) {
        // TODO: crash recovery init -> check all bloom filters and index chunks, init chunk number
        // correctly, and main bloom filter correctly
        // chunk number will be the lower number of bloom filter and index chunks found
        // e.g if index_chunk000.dat, index_chunk001.dat and bf_chunk000.dat is found, only chunk 0
        // has been written
        // main bloom filter contains [0, curr_chunk_num) and curr bloom filter contains
        // curr_chunk_num link data
    }

    /**
     * @RETURNS: Action worker thread needs to take -> continue crawling, done, or done+signal
     */
    WorkerAction addParsedPage(HtmlParser &&parser, DiscoveredLink &&link_data) {
        LockGuard indexer_guard(indexer_mutex);
        {
            LockGuard bloom_guard(bloom_mutex);
            if (main_bloom.contains(link_data.link) || curr_bloom.contains(link_data.link)) {
                return WorkerAction::Continue;
            }
            // NOTE: we only insert into bloom_filter here to maintain checkpoint states better,
            // this comes at the cost of occasional duplicates in frontier store
            curr_bloom.insert(link_data.link);
        }
        auto success = indexer.insert(std::move(parser), std::move(link_data));
        if (!success) {
            return WorkerAction::Continue;
        }
        num_links_crawling--;
        num_links_crawled++;

        if (num_links_crawled % config.num_links_per_chunk == 0) {
            LockGuard bloom_guard(bloom_mutex);
            cerr << "!!!\nSaving chunk: " << chunk_num << "...\n";
            saveCheckpoint(config); // TODO: consider using 2 separate instances -> allow 1 to write
                                    // and 1 to continue
            cerr << "Successfully saved chunk: " << chunk_num - 1 << "\n!!!\n";
        }

        if (num_links_crawled + num_links_crawling >= config.total_num_links) {
            if (num_links_crawling == 0) {
                return WorkerAction::ExitAndSignalDone;
            }
            return WorkerAction::Exit;
        }
        num_links_crawling++;
        return WorkerAction::Continue;
    }

    void forceSave() {
        LockGuard indexer_guard(indexer_mutex);
        LockGuard bloom_guard(bloom_mutex);
        saveCheckpoint(config);
    }

    void printStats(ostream &os) {
        LockGuard guard(indexer_mutex);
        os << "[stats] links_crawled=" << num_links_crawled << " chunks_written=" << chunk_num
           << " intended_total_links=" << config.total_num_links
           << " progress=" << (num_links_crawled * 100 / config.total_num_links) << "%\n";
    }

  private:
    Self::Mutex indexer_mutex;
    Self::Mutex bloom_mutex;

    uint64_t num_links_crawling;
    uint64_t num_links_crawled;
    uint16_t chunk_num;

    Bloomfilter main_bloom; // accumulates all seen links (except current chunk)
    Bloomfilter curr_bloom; // accumulates links since last checkpoint
    IndexChunkWriter indexer;
    const Self::string folder;
    const Config &config;

    void saveCheckpoint(const Config &config) {
        indexer.write(config.getIndexChunkFilepath(chunk_num));
        curr_bloom.write(config.getBfCheckpointPath(chunk_num));
        main_bloom.combine(curr_bloom);
        curr_bloom.clear();
        chunk_num++;
    }
};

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
};

struct ThreadArgs {
    int tid;
    const Config config;
    SharedState &shared_state;
};

void *worker_thread(void *arg) {
    auto *state = reinterpret_cast<ThreadArgs *>(arg);
    auto &[tid, config, shared] = *state;
    Crawler crawler;
    Self::string link;
    uint8_t dist;

    cerr << "[thread " << tid << "] started\n";

    while (true) {
        auto [q_num, data] = shared.selection_queues.getNext(tid);
        if (!data.has_value()) {
            LockGuard signal_guard(shared.signal_mutex);
            if (shared.signal == MainThreadSignal::None) {
                cerr << "[thread " << tid << "] requesting refill from frontier store\n";
                shared.signal = MainThreadSignal::Refill;
                shared.signal_cv.signal();
            }
            cerr << "[thread " << tid << "] waiting for refill\n";
            while (shared.signal != MainThreadSignal::None &&
                   shared.signal != MainThreadSignal::Empty) {
                shared.refill_done_cv.wait(shared.signal_mutex);
            }
            if (shared.signal == MainThreadSignal::Empty) {
                cerr << "[thread " << tid << "] no work left\n";
                break;
            }
            continue;
        }

        if (config.withinRange(q_num)) {
            dist = data->data.dist_from_seed;
            link = data->link;
            cerr << "[thread " << tid << "] crawling: [" << link << "] dist=" << (int)dist << "\n";

            auto crawl_result = crawler.crawl(link);
            if (crawl_result.size() == 0) {
                cerr << "[thread " << tid << "] crawl failed: [" << link << "] because "
                     << crawler.failure_reason << "\n";
                continue;
            }

            cerr << "[thread " << tid << "] crawl ok: [" << link
                 << "] response_size=" << crawl_result.size() << "\n";

            HtmlParser parser(crawl_result.cstr(), crawl_result.size());
            // TODO: determine if a parsed page is worth indexing
            // - ignore specific words (maybe a specific hashset blacklist)
            // - word freq? we ignore words with low frequency
            // - length of page
            // TODO: add all these factors to the DiscoveredLink struct for ranker, also include:
            // - num title words
            // - ...
            cerr << "[thread " << tid << "] parsed " << parser.links.size() << " links from ["
                 << link << "]\n";
            if (dist < max_seed_dist_depth) {
                int new_links = 0;
                int bloom_hits = 0;
                for (const auto &link_to_explore : parser.links) {
                    {
                        // NOTE: this is not needed, but reduces the number of duplicates in
                        // frontier_store. Its ok if frontier_store has duplicates (might happen on
                        // crash restarts)
                        LockGuard guard(shared.frontier_bloom_mutex);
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
                cerr << "[thread " << tid << "] potential new_links=" << new_links
                     << " bloom_hits=" << bloom_hits << "\n";
            } else {
                cerr << "[thread " << tid
                     << "] max seed distance depth reached, ignoring outgoing links\n";
            }

            auto action =
                shared.checkpoint_manager.addParsedPage(std::move(parser), std::move(data.value()));
            bool should_exit = false;
            switch (action) {
            case WorkerAction::ExitAndSignalDone: {
                LockGuard signal_guard(shared.signal_mutex);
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
        } else {
            cerr << "[thread " << tid << "] q_num=" << q_num << " not in range, skipping\n";
        }
    }

    cerr << "[thread " << tid << "] exiting\n";
    return nullptr;
}

bool insertSeedListLinks(const Self::string &seed_list, FrontierStore &frontier_store,
                         Bloomfilter &bloom_filter) {
    cerr << "[main] opening seed file: " << seed_list << "\n";
    int fd = open(seed_list.cstr(), O_RDONLY);
    if (fd == -1) {
        cerr << "Failed to open seed file: " << seed_list << "\n";
        return false;
    }

    struct stat st;
    fstat(fd, &st);
    size_t filesize = st.st_size;
    cerr << "[main] seed file size: " << filesize << " bytes\n";

    char *data = static_cast<char *>(mmap(nullptr, filesize, PROT_READ, MAP_PRIVATE, fd, 0));
    close(fd);

    if (data == MAP_FAILED) {
        cerr << "Failed to mmap seed file\n";
        return false;
    }

    int count = 0;
    const char *cur = data;
    const char *end = data + filesize;
    while (cur < end) {
        while (cur < end && std::isspace(*cur))
            ++cur;
        const char *token_start = cur;
        while (cur < end && !std::isspace(*cur))
            ++cur;
        if (cur > token_start) {
            Self::string url(token_start, cur - token_start);
            cerr << "[main] seed: [" << url << "]\n";
            auto link_data = DiscoveredLink{0, url};
            frontier_store.insert(link_data, LinkTierList::S_tier);
            bloom_filter.insert(link_data.link);
            count++;
        }
    }
    munmap(data, filesize);
    cerr << "[main] inserted " << count << " seed links\n";
    return true;
}

bool fileExists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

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
        ("t,total", "Total number of machines running", cxxopts::value<int>())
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
    const auto total_num_machines = result["total"].as<int>();

    assert(num_queues % total_num_machines == 0);

    Config config(machine_id, total_num_machines, num_links_per_chunk * num_chunks,
                  num_links_per_chunk, num_chunks, working_folder);

    cerr << "[main] config: total_links=" << config.total_num_links
         << " links_per_chunk=" << config.num_links_per_chunk << " chunks=" << config.num_chunks
         << " machine=" << config.machine_id << " total_machines=" << config.total_num_machines
         << "\n";

    SharedState state = {
        .frontier_store = FrontierStore::make(working_folder),
        .selection_queues = SelectionQueues(),
        .signal_mutex = {},
        .signal = MainThreadSignal::None,
        .signal_cv = {},
        .refill_done_cv = {},
        .frontier_bloom_mutex = {},
        .frontier_bloom_filter = Bloomfilter(config.total_num_links, bloom_filter_fp_rate),
        .checkpoint_manager = {working_folder, config},
    };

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
    Self::vector<ThreadArgs> thread_args;
    thread_args.reserve(MAX_THREADS);
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        thread_args.emplaceBack(i, config, state);
        pthread_create(worker_threads + i, NULL, worker_thread, &thread_args.back());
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
        state.signal = MainThreadSignal::None;
        state.refill_done_cv.broadcast();
    }

    cerr << "[main] joining threads\n";
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_join(worker_threads[i], NULL);
        cerr << "[main] joined thread " << (int)i << "\n";
    }

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();

    cerr << "[main] done, took: " << elapsed / 1000.0 << "s\n";
    state.checkpoint_manager.printStats(cerr);

    return 0;
}