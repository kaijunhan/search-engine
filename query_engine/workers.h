#pragma once

#include "HashTable.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "epoll.h"
#include "ranker.h"
#include "smart_ptr.h"
#include <atomic>
#include <cstddef>
#include <pthread.h>

constexpr uint32_t MAX_RESULTS = 100;
constexpr size_t REQUEST_POOL_SIZE = 32;

struct SearchQuery {
    Self::string key;
    Self::string value;
};

struct SharedState {
    const Self::string *query = nullptr;
    const Self::vector<Self::string> *chunk_paths = nullptr;

    pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;

    // Everything below here should need the mutex to access or write
    std::atomic<size_t> next_chunk_idx{0};
    std::atomic<size_t> successful_tasks{0};
    std::atomic<size_t> total_matches{0};

    // Every process finding results for the same query should use the same ranker
    Self::SharedPtr<QueryRanker> ranker;
};

struct RemoteRankedResult {
    Self::string url;
    Self::string title;
    Self::string description;
    uint32_t score = 0;
};

struct LocalRankedResults {
    size_t total_matches = 0;
    Self::vector<Self::UniquePtr<RankedDocument>> ranked_results;
};

struct ShardTask {
    Self::string endpoint;
    Self::string query;
    size_t shard_index = 0;
    size_t top_k = MAX_RESULTS;
    bool ok = false;
    size_t total_matches = 0;
    Self::vector<RemoteRankedResult> results;
};

// Connection lifecycle states (mirrors crawler's NetworkStates)
enum class ShardPhase { Connecting, Sending, Receiving, Done, Failed };

// Per-shard connection state (mirrors crawler's InFlightRequest)
struct ShardConnection {
    ShardPhase state = ShardPhase::Connecting;
    size_t shard_index = 0;
    Self::string endpoint;
    Self::string request;
    size_t bytes_sent = 0;
    Self::string raw_response;
};

enum class ShardFdType : bool { Wakeup, Shard };

// Epoll-based shard coordinator (mirrors crawler's EpollCrawler pattern)
class EpollShardCoordinator : public EpollLoop<ShardFdType> {
  public:
    EpollShardCoordinator(const Self::string &query, size_t requested_k);
    ~EpollShardCoordinator();

    void onReadable(int fd) override;
    void onWritable(int fd) override;
    void onError(int fd) override;
    void onIdle() override;

    size_t getTotalMatches() const { return total_matches; }
    Self::vector<RemoteRankedResult> &getMergedResults() { return merged; }
    void aggregate();

  private:
    void drop(int fd);
    void checkConnect(int fd, ShardConnection &conn);
    void trySend(int fd, ShardConnection &conn);
    void tryRecv(int fd, ShardConnection &conn);
    void initConnections();

    Self::HashTable<int, ShardConnection> connections;
    Self::string query;
    size_t requested_k;

    size_t successful_shards = 0;
    size_t total_matches = 0;
    Self::vector<RemoteRankedResult> merged;
};

void *worker_thread(void *arg);

bool initialize_shard_address_cache();

extern Self::vector<Self::string> index_locations;
extern Self::vector<Self::string> shard_endpoints;
extern bool distributed_query_mode;

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);

LocalRankedResults execute_local_query(const Self::string &query);

Self::vector<RemoteRankedResult>
convert_local_ranked_results(Self::vector<Self::UniquePtr<RankedDocument>> &ranked_results);

void *shard_task_thread(void *arg);

void execute_distributed_query_epoll(const Self::string &query, size_t requested_k,
                                     size_t &total_matches,
                                     Self::vector<RemoteRankedResult> &merged);

void *worker_thread(void *arg);