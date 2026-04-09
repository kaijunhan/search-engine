#pragma once

#include "HashTable.h"
#include "epoll.h"
#include "frontier_store.h"
#include "selection_queues.h"
#include <limits>
#include <sys/types.h>

enum class PeerState { Disconnected, Connecting, Connected, Self };

enum class SendState { Idle, SendingSize, SendingData };

enum class ReadState { ReadingSize, ReadingData };

struct PeerConnection {
    int fd;
    uint8_t bytes;
    uint8_t size;
    uint32_t num_links_left;
    PeerState state;
    SendState send_state;
    char buffer[std::numeric_limits<uint8_t>::max()]; // stores serialized DiscoveredLink

    void reset();

    void resetSend();
};

struct InboundConnection {
    ReadState read_state;
    uint8_t current_size;
    int bytes_read;
    char buffer[2048];
};

struct PeerInfo {
    Self::string host;
    Self::string port;
    uint32_t ip;
};

class IPCWorker : public EpollLoop<DefaultFdType> {
  public:
    IPCWorker(int machine_id, Self::vector<PeerInfo> &&peers, SelectionQueues &queues,
              FrontierStore &store);

    ~IPCWorker();

    void run() override;

    void stop() override;

    // called anytime we want to trigger a send to all fds
    void triggerSend();

    void onReadable(int fd) override;
    void onWritable(int fd) override;
    void onError(int fd) override;
    void onIdle() override;

  private:
    const int machine_id;
    int send_trigger_fd;
    int listen_fd;
    Self::vector<PeerInfo> peer_infos;             // ip/host/port to retry connection if needed
    Self::vector<PeerConnection> peer_connections; // represents actual state of connection
    Self::HashTable<int, int> fd_to_peers;
    Self::HashTable<int, InboundConnection> inbound_connections;
    SelectionQueues &selection_queues;
    FrontierStore &frontier_store;

    // remove this fd and reset the peer connection
    void drop(int fd);

    void dropInbound(int fd);

    // same as drop but uses the machine index
    void resetPeer(int index);

    bool tryConnect(int index);

    void clearSendTrigger();

    void pullNextLink(int index);

    void readIncomingLinks(int fd);

    bool finishConnect(int fd, int peer_index);

    void shutdownAll();
};