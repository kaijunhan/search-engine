#pragma once

#include "HashTable.h"
#include "LinuxGet.h"
#include "circular_buffer.h"
#include "config.h"
#include "connection_cache.h"
#include "dns_cache.h"
#include "epoll.h"
#include "lock.h"
#include "robots_cache.h"
#include "selection_queues.h"
#include "smart_ptr.h"
#include "types.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

// Connection lifecycle states
enum class NetworkStates {
    Connecting,
    SSLHandshake,
    Sending,
    ReadingHeader,
    ReadingBody,
};

// HTTP reqeust state
struct InFlightRequest {
    static constexpr uint32_t MAX_BYTES_ALLOWED = 5000000;
    bool is_robot;
    DiscoveredLink link;
    ParsedUrl url;
    int redirect_count;
    Self::UniquePtr<SocketWrapper> socket_wrapper;

    NetworkStates state;
    Self::string request;

    size_t bytes; // sending/receiving bytes

    Self::string response_header;
    Self::string response_body;
    std::optional<HttpHeaderParser> parsed_header;
};

enum class EncodingType {
    None,
    Chunked,
    Gzip,
    ChunkedGzip,
};

enum class CrawlerSignal : uint64_t {
    Refill = 1,
    Shutdown = 2,
};

struct EPollCrawlResult {
    EncodingType enc_type;
    ContentType con_type;
    DiscoveredLink link;
    Self::string content;
};

struct alignas(L1CacheSize) EPollCrawlResultQueue {
    Self::Mutex mutex;
    Self::CV cv;
    CircularBuffer<EPollCrawlResult> results;
    bool stopped;
};

struct EPollCrawlResultQueues {
    EPollCrawlResultQueue queues[num_worker_threads];
};

/**
Represents shared state between epoll crawlers
*/
struct SharedEpollState {
    alignas(L1CacheSize) ConnectionCache connection_cache; // to cache reusable sockets
    alignas(L1CacheSize) DNSCache dns_cache;               // to cache lookups
    alignas(L1CacheSize) RobotsCache robots_cache;         // to cache robots lookups
    alignas(L1CacheSize) Self::Mutex mutex;
    Self::HashTable<Self::string, CircularBuffer<DiscoveredLink>> pending_robots;
};

class EpollCrawler : public EpollLoop<DefaultFdType> {
  public:
    EpollCrawler(SelectionQueues &q, EPollCrawlResultQueues &res_q, SharedEpollState &state,
                 int refill_fd, int shutdown_fd, int max_inflight = max_in_flight_epoll);

    ~EpollCrawler();

    // data is ready to be read
    // can either be a hashshake retry, a recv header or recv body
    void onReadable(int fd) override;

    // data is ready to be sent
    // can either be a connection, a SSL, or actually sending bytes
    void onWritable(int fd) override;

    void onError(int fd) override;
    void onIdle() override;
    void run() override;
    void stop() override;

    void refillDone();

  private:
    static constexpr int redirect_limit = 5;
    static constexpr int robots_redirect_limit = 2;
    static constexpr auto num_file_extensions = 64;
    static constexpr auto longest_ext = 8;
    SelectionQueues &selection_queues;     // to pull connections from
    EPollCrawlResultQueues &result_queues; // to push results to
    SharedEpollState &shared;

    std::atomic<bool> refill_requested;
    int wait_trigger;
    int max_inflight;
    int refill_fd;
    int shutdown_fd;
    Self::HashTable<int, InFlightRequest> connections;
    Self::HashSet<Self::string_view> ban_list;

    static Self::string makeConnectionCacheKey(bool is_ssl, const Self::string_view &host,
                                               const Self::string_view &port);

    void drop(int fd);
    bool isBanned(const ParsedUrl &URL);
    void createInFlightRequest(DiscoveredLink &&discovered_link, int redirect_count);
    void handshake(int fd, InFlightRequest &req);
    void readHeader(int fd, InFlightRequest &req);
    void parseHeader(int fd, InFlightRequest &req, int body_offset);
    void readBody(int fd, InFlightRequest &req);
    void connect(int fd, InFlightRequest &req);
    void send(int fd, InFlightRequest &req);
    void queueResults(int fd, InFlightRequest &req, EncodingType type);
    void spawnPending();
    void createRobotsRequest(ParsedUrl &&URL, DiscoveredLink &&discovered_link, bool is_ssl,
                             int redirect_count);
    void invalidateRobots(const Self::string_view &host);
    void drainPendingRobots(const Self::string_view &host);
};