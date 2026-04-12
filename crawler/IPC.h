#pragma once

#include "HashTable.h"
#include "epoll.h"
#include "frontier_store.h"
#include "hashset.h"
#include "selection_queues.h"
#include "smart_ptr.h"
#include <limits>
#include <sys/types.h>

enum class ConnectionState { Connecting, Connected };

enum class SendState { Idle, SendingSize, SendingData };

enum class ReadState { ReadingSize, ReadingData };

struct InboundConnection {
    int fd;
    ReadState read_state;
    uint8_t current_size;
    int bytes_read;
    char buffer[std::numeric_limits<uint8_t>::max() + 1];
};

struct OutboundConnection {
    int fd;
    ConnectionState conn_state;
    SendState send_state;
    int peer_num;
    uint16_t port;
    uint8_t data_size;
    uint8_t bytes_sent;
    char buffer[std::numeric_limits<uint8_t>::max() + 1]; // stores serialized DiscoveredLink
};

struct PeerConnection {
    uint32_t ip;
    Self::HashSet<uint16_t> retry_ports;
    Self::HashSet<int> idle_fds;
    std::chrono::steady_clock::time_point next_retry;
    int backoff_ms = initial_backoff_ms;

    static constexpr auto initial_backoff_ms = 100;
    static constexpr auto max_backoff_ms = 30000;
};

struct PeerInfo {
    uint32_t ip;
    std::pair<uint16_t, uint16_t> port_range;
};

class IPCWorker : public EpollLoop<DefaultFdType> {
  public:
    IPCWorker(int machine_id, const Self::vector<PeerInfo> &peers, SelectionQueues &queues,
              FrontierStore &store);

    ~IPCWorker();

    void run() override;

    void stop() override;

    void onReadable(int fd) override;
    void onWritable(int fd) override;
    void onError(int fd) override;
    void onIdle() override;

  private:
    const int machine_id;
    const int estimated_connections;
    Self::HashSet<int> listen_fds;
    Self::vector<PeerConnection> peer_connections; // ip and available ports to try connecting on
    // Self::HashTable<int, int> fd_to_peers;
    Self::HashTable<int, InboundConnection> inbound_connections;
    Self::HashTable<int, Self::UniquePtr<OutboundConnection>> outbound_connections;
    SelectionQueues &selection_queues;
    FrontierStore &frontier_store;

    // remove this fd and reset the peer connection
    void drop(int fd);
    void dropInbound(int fd);
    void dropOutbound(int fd);

    void tryConnect(int index);

    void readIncomingLinks(int fd);

    bool finishConnect(int fd);

    void shutdownAll();

    void resetOutboundConnection(Self::UniquePtr<OutboundConnection> &connection);

    bool rearmOutboundConnection(Self::UniquePtr<OutboundConnection> &connection);
};