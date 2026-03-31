#pragma once

#include "BloomFilter.h"
#include "checkpoint_manager.h"
#include "frontier_store.h"
#include "helpers.h"
#include "selection_queues.h"
#include "signals.h"
#include <netdb.h>
#include <sys/poll.h>

struct SenderBackoffTimer {
    uint32_t delay_ms;
    uint64_t next_send_ms;

    static constexpr uint32_t max_delay_ms = 60000;

    SenderBackoffTimer();
    void success();
    void failure();
    bool ready();
    uint64_t now();
};

/**
Represents all shared state between threads
Is aligned to 64 to minimize cache line bouncing
*/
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

    alignas(64) std::atomic<bool> receiver_done;

    struct alignas(64) SenderSyncEntry {
        Self::Mutex mutex;
        Self::CV cv;
        SenderAction action;
        SenderBackoffTimer timer;
    };
    alignas(64) Self::vector<SenderSyncEntry> sender_sync; // indexed by machine ID
};

////////////////////////// crawler worker threads //////////////////////////////////
struct CrawlerThreadArgs {
    int tid;
    const Config config;
    SharedState &shared_state;
};

void *crawlerThread(void *arg);

/////////////////////////////////////END////////////////////////////////////////////

///////////////// listening & handler threads from peers ///////////////////////////

bool recvAll(int fd, char *buf, size_t len);

struct ReceiverArgs {
    int listen_fd;
    FrontierStore &frontier_store;
    std::atomic<bool> &receiver_done;
};

struct PeerHandlerArgs {
    int peer_fd;
    FrontierStore &frontier_store;
};

void *peerHandlerThread(void *arg);
void *receiverThread(void *arg);

/////////////////////////////////////END////////////////////////////////////////////

///////////////////// thread to send to peer machines //////////////////////////////

struct SenderArgs {
    int target;
    PeerHost peer;
    SharedState &shared_state;
};

bool tryDrainRemoteBucket(SelectionQueues &queues, int target, const PeerHost &peer);
// persistent sender thread: waits for wakeup signal, then connects and drains remote bucket
void *senderThread(void *arg);
