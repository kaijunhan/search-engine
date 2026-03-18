#include "HtmlParser.h"
#include "StringLib.h"
#include "crawler.h"
#include "frontier_store.h"
#include "indexer.h"
#include "lock.h"
#include "types.h"
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <cxxopts.hpp>
#include <iostream>
#include <optional>

using namespace std;
using namespace Self;

constexpr uint64_t MAX_THREADS = 16;
constexpr auto NUM_QUEUES = 60;

/**
 * Used to round-robin select links -> ideally prevents spamming a site
 */
class SelectionQueues {
  public:
    struct Result {
        int index;
        std::optional<LinkData> data;
    };

    SelectionQueues() : queue_index(0) {}

    void insert(LinkData &&str) {
        auto h = hash(str); // TODO: hash only domain and not full link
        Self::LockGuard guard(mutexes[h]);
        queues[h].push(std::move(str));
    }

    /**
     * @RETURNS: queue number and LinkData instance if present, else nullopt
     */
    Result getNext() {
        const auto curr_index = fetchIncrMod(queue_index, NUM_QUEUES);
        Self::LockGuard guard(mutexes[curr_index]);
        if (queues[curr_index].size() > 0) {
            return {curr_index, queues[curr_index].pull()};
        }
        return {curr_index, std::nullopt};
    }

  private:
    std::atomic<int> queue_index;
    CircularBuffer<LinkData> queues[NUM_QUEUES];
    Self::Mutex mutexes[NUM_QUEUES];

    uint32_t hash(const LinkData &data) { return strHash(data.getLink()) % NUM_QUEUES; }

    static int fetchIncrMod(std::atomic<int> &num, const int range) {
        // Uses this example as a basis:
        // https://en.cppreference.com/w/cpp/atomic/atomic/compare_exchange
        auto old_val = num.load(std::memory_order_relaxed); // put current val into old_val
        int new_val;
        do {
            new_val = (old_val + 1) % range;
        } while (!num.compare_exchange_weak(
            old_val, new_val, std::memory_order_release,
            std::memory_order_relaxed)); // make new_val the new value, if it fails, then puts
                                         // new_val into old_val and retry
        return old_val;
    }
};

enum class MainThreadSignal { None, Refill, Done };

struct Config {
    const int machine_id;
    const int total_num_machines;
    const uint64_t total_num_links;
    const uint64_t num_links_per_chunk;
    const uint64_t num_chunks;
    const Self::string output_folder;

    Self::string getChunkFilepath(uint32_t n) const {
        char buf[16];
        snprintf(buf, sizeof(buf), "%03u", n);
        return output_folder + "/chunk" + buf + ".dat";
    }

    bool withinRange(int queue_index) const {
        const auto range = NUM_QUEUES / total_num_machines;
        const auto index_start = machine_id * range;
        const auto index_end = index_start + range;
        return index_start <= queue_index && queue_index < index_end;
    }
};

struct SharedState {
    // these two are thread-safe across each tier
    FrontierStore &frontier_store;
    SelectionQueues selection_queues;

    // these are all protected by signal_mutex
    Self::Mutex signal_mutex;
    MainThreadSignal signal;
    Self::CV signal_cv;
    Self::CV refill_done_cv;

    // these are all protected by indexer_mutex
    Mutex indexer_mutex;
    IndexChunkWriter indexer;
    uint32_t num_chunks_written;
    uint64_t num_links_crawled;
    uint64_t num_links_crawling;
};

struct ThreadArgs {
    int tid; // in case we ever need
    const Config config;
    SharedState &shared_state;
};

void *worker_thread(void *arg) {
    auto *state = reinterpret_cast<ThreadArgs *>(arg);
    auto &[tid, config, shared] = *state;
    Crawler crawler;
    Self::string link;
    uint8_t dist;

    while (true) {
        auto [q_num, data] = shared.selection_queues.getNext();
        if (!data.has_value()) {
            LockGuard signal_guard(shared.signal_mutex);
            // check if refill signal has been sent -> only want to send 1 at a time
            if (shared.signal == MainThreadSignal::None) {
                shared.signal = MainThreadSignal::Refill;
                shared.signal_cv.signal();
            }
            // wait for main to finish refilling before retry
            while (shared.signal != MainThreadSignal::None) {
                shared.refill_done_cv.wait(shared.signal_mutex);
            }
            continue;
        }

        if (config.withinRange(q_num)) {
            // belongs to this machine
            dist = data->getDist();
            link = data->getLink();
            auto crawl_result = crawler.crawl(link);
            // If there is some error while crawling, then we don't do anything
            if (crawl_result.size() == 0) {
                continue;
            }
            // TODO: can consider running a separate worker thread that parses -> idea being that a
            // network requests can go simultaneously with parsing
            HtmlParser parser(crawl_result.cstr(), crawl_result.size());
            for (const auto &link_to_explore : parser.links) {
                const auto link_data = LinkData(dist + 1, link_to_explore.URL);
                shared.frontier_store.insert(link_data, link_data.getLinkTier());
            }
            {
                LockGuard indexer_guard(shared.indexer_mutex);
                shared.indexer.insert(std::move(parser), std::move(data.value()));
                shared.num_links_crawling--;
                shared.num_links_crawled++;
                if (shared.num_links_crawled % config.num_links_per_chunk == 0) {
                    cout << "Writing Index Chunk " << shared.num_chunks_written;
                    // shared.indexer.write(config.getChunkFilepath(shared.num_chunks_written++));
                }
                // other threads may still be crawling, so we break if sum == total
                if (shared.num_links_crawled + shared.num_links_crawling ==
                    config.total_num_links) {
                    if (shared.num_links_crawling == 0) {
                        LockGuard signal_guard(shared.signal_mutex);
                        shared.signal = MainThreadSignal::Done;
                        shared.signal_cv.signal();
                    }
                    break;
                }
                shared.num_links_crawling++;
            }
        } else {
            // TODO: send to other machines
        }
    }
    return nullptr;
}

int main(int argc, char *argv[]) {
    // Seeding randomness
    std::srand(std::time(0));

    cxxopts::Options options("IndexBuilder", "Builds the index for a search engine");
    // clang-format off
    options.add_options()
        ("h,help", "Print help")
        ("f,folder", "Frontier Folder", cxxopts::value<std::string>())
        ("o,output", "Output Folder", cxxopts::value<std::string>())
        ("n,number", "Number of links per index chunk", cxxopts::value<uint64_t>())
        ("c,chunks", "Number of index chunks to make", cxxopts::value<uint64_t>())
        ("m,machine", "Machine number of this process", cxxopts::value<int>()) // assumes 0 - n-1 given n total machines running
        ("t,total", "Total number of machines running", cxxopts::value<int>())
    ;
    // clang-format on
    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        std::cout << options.help() << std::endl;
        return 0;
    }

    const auto folder = result["folder"].as<std::string>();
    const auto output_folder = result["output"].as<std::string>();
    const auto num_links_per_chunk = result["number"].as<uint64_t>();
    const auto num_chunks = result["chunks"].as<uint64_t>();
    const auto machine_id = result["machine"].as<int>();
    const auto total_num_machines = result["total"].as<int>();

    assert(NUM_QUEUES % total_num_machines == 0);

    // init variables
    Config config = {
        .machine_id = machine_id,
        .total_num_machines = total_num_machines,
        .total_num_links = num_links_per_chunk * num_chunks,
        .num_links_per_chunk = num_links_per_chunk,
        .num_chunks = num_chunks,
        .output_folder = output_folder,
    };

    SharedState state = {
        .frontier_store = FrontierStore::make(folder),
        .selection_queues = SelectionQueues(),
        .signal_mutex = {},
        .signal = MainThreadSignal::None,
        .signal_cv = {},
        .refill_done_cv = {},
        .indexer_mutex = {},
        .indexer = IndexChunkWriter(),
        .num_chunks_written = 0,
        .num_links_crawled = 0,
        .num_links_crawling = MAX_THREADS, // used as a barrier
    };

    // pipeline: frontier_store -> (main batches) -> selection_queues -> (worker threads crawl)
    constexpr size_t num_per_batch = 2000; // arbitrarily chosen number
    const auto refill = [&]() {
        auto batch = min(state.frontier_store.size(), num_per_batch); // process in batches
        for (uint64_t j = 0; j < batch; ++j) {
            auto data = state.frontier_store.get(generateTier());
            if (!data.has_value()) {
                continue;
            }
            state.selection_queues.insert(std::move(data.value()));
        }
    };

    refill(); // refill once before spawning threads
    pthread_t worker_threads[MAX_THREADS];
    Self::vector<ThreadArgs> thread_args; // can't use array since no default constructor
    thread_args.reserve(MAX_THREADS);
    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        thread_args.emplaceBack(i, config, state);
        pthread_create(worker_threads + i, NULL, worker_thread, &thread_args.back());
    }

    while (true) {
        Self::LockGuard guard(state.signal_mutex);
        while (state.signal == MainThreadSignal::None) { // wait until workers need smtg
            state.signal_cv.wait(state.signal_mutex);
        }

        if (state.signal == MainThreadSignal::Done) {
            break;
        }
        // must be a refill signal otherwise
        refill();
        state.signal = MainThreadSignal::None;
        state.refill_done_cv.broadcast();
    }

    for (uint8_t i = 0; i < MAX_THREADS; ++i) {
        pthread_join(worker_threads[i], NULL);
    }

    return 0;
}