#pragma once

#include "HashTable.h"
#include "epoll.h"
#include "selection_queues.h"

enum class PeerState { Disconnected, Connecting, Connected };

struct PeerConnection {
    int fd;
    PeerState state;
};

struct PeerInfo {
    Self::string host;
    uint16_t port;
};

class IPCWorker : public EpollLoop<DefaultFdType> {
  public:
    IPCWorker(int machine_id, Self::vector<PeerInfo> &&peers, SelectionQueues &queues);

    void run();

    void stop();

    // called anytime we want to trigger a send to all fds
    void triggerSend();

  private:
    int machine_id;
    int send_trigger_fd;
    std::atomic<bool> stopped;
    Self::vector<PeerInfo> peers;
    Self::HashTable<int, int> fd_to_peers;
    SelectionQueues &selection_queues;
};