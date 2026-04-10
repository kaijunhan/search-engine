#pragma once

#include "BloomFilter.h"
#include "HashTable.h"
#include "LinuxGet.h"
#include "config.h"
#include "disk_queue.h"
#include "epoll.h"
#include "frontier_store.h"
#include "link_data.h"
#include "selection_queues.h"
#include "smart_ptr.h"
#include "types.h"
#include "workers.h"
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
    static constexpr uint32_t MAX_BYTES_ALLOWED = 1000000;
    static_assert(MAX_BYTES_ALLOWED < DiskQueue<DiscoveredLink>::DEFAULT_FILESIZE *
                                              DiskQueue<DiscoveredLink>::FILEBLOCK_SIZE -
                                          sizeof(SingleChunkMetadata));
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

enum class CrawlerSignal : uint64_t {
    Refill = 1,
    Shutdown = 2,
};

class EpollCrawler : public EpollLoop<DefaultFdType> {
  public:
    EpollCrawler(int tid, SharedState &state, SharedEpollState &epoll_state, int refill_fd,
                 std::atomic<bool> &refill_flag, int shutdown_fd,
                 int max_inflight = max_in_flight_epoll);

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

  private:
    int tid;
    static constexpr int redirect_limit = 5;
    static constexpr int robots_redirect_limit = 2;
    static constexpr auto num_file_extensions = 64;
    static constexpr auto longest_ext = 8;
    SharedState &shared_state;
    SharedEpollState &epoll_state;

    std::atomic<bool> &refill_requested;
    int wait_trigger;
    int max_inflight;
    int refill_fd;
    int shutdown_fd;
    Self::HashTable<int, InFlightRequest> connections;
    size_t total_buffered_bytes;
    CircularBuffer<EPollCrawlResult> pending_results;
    Self::HashSet<Self::string_view> ban_list;
    Self::vector<std::pair<size_t, int>> ranked;

    static Self::string makeConnectionCacheKey(bool is_ssl, const Self::string_view &host,
                                               const Self::string_view &port);

    void drop(int fd);
    bool addBufferedBytes(int fd, size_t added);
    bool isBanned(const ParsedUrl &URL);
    void createInFlightRequest(DiscoveredLink &&discovered_link, int redirect_count);
    void handshake(int fd, InFlightRequest &req);
    void readHeader(int fd, InFlightRequest &req);
    void parseHeader(int fd, InFlightRequest &req, int body_offset);
    void readBody(int fd, InFlightRequest &req);
    void connect(int fd, InFlightRequest &req);
    void send(int fd, InFlightRequest &req);
    void queueResults(int fd, InFlightRequest &req, EncodingType type);
    void drainPendingResults();
    void spawnPending();
    void createRobotsRequest(ParsedUrl &&URL, DiscoveredLink &&discovered_link, bool is_ssl,
                             int redirect_count);
    void invalidateRobots(const Self::string_view &host);

    void pushResult(EPollCrawlResult &&result);
    int pickSmallestResultQueue();
};