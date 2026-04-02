#pragma once

#include "HashTable.h"
#include "LinuxGet.h"
#include "circular_buffer.h"
#include "config.h"
#include "dns_cache.h"
#include "lock.h"
#include "selection_queues.h"
#include "types.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

enum class FdType { Crawler, SyncOutbound, SyncInbound, Wakeup };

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
    DiscoveredLink link;
    ParsedUrl url;
    int redirect_count;
    SocketWrapper socket_wrapper;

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
    EncodingType type;
    DiscoveredLink link;
    Self::string content;
};

struct alignas(64) EPollCrawlResultQueue {
    Self::Mutex mutex;
    Self::CV cv;
    CircularBuffer<EPollCrawlResult> results;
    bool stopped;
};

struct EPollCrawlResultQueues {
    EPollCrawlResultQueue queues[num_worker_threads];
};

struct EpollLoop {
    EpollLoop(int max_inflight);

    ~EpollLoop();

    // add an fd and event to listen to
    void add(int fd, uint32_t events, FdType type);

    // modify an existing fd's event
    void mod(int fd, uint32_t events);

    // stop listening to this fd
    void remove(int fd);

    // handle up to MAX_EVENTS number of fds
    bool poll(int timeout_ms = 100);

    // stop this thread
    virtual void stop();

    // start this thread
    virtual void run();

    // wake this thread up
    void wake();

    virtual void onReadable(int fd) = 0;
    virtual void onWritable(int fd) = 0;
    virtual void onError(int fd) = 0;
    virtual void onIdle() = 0;

  private:
    static constexpr int MAX_EVENTS = 128;

    int wakeup_fd;
    int epoll_fd;

    Self::HashTable<int, FdType> tags;
    epoll_event events[MAX_EVENTS];
    std::atomic<bool> running{true};
};

struct EpollCrawler : EpollLoop {
    EpollCrawler(SelectionQueues &q, EPollCrawlResultQueues &res_q, DNSCache &cache, int refill_fd,
                 int shutdown_fd, int max_inflight = max_in_flight_epoll);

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
    static constexpr auto num_file_extensions = 64;
    static constexpr auto longest_ext = 6;
    SelectionQueues &selection_queues;     // to pull connections from
    EPollCrawlResultQueues &result_queues; // to push results to
    DNSCache &dns_cache;                   // to cache lookups

    std::atomic<bool> refill_requested;
    int wait_trigger;
    int max_inflight;
    int refill_fd;
    int shutdown_fd;
    Self::HashTable<int, InFlightRequest> connections;
    Self::HashTable<Self::string_view, bool> ban_list;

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
};