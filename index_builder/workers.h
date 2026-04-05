// #pragma once

// #include "BloomFilter.h"
// #include "checkpoint_manager.h"
// #include "frontier_store.h"
// #include "helpers.h"
// #include "selection_queues.h"
// #include "signals.h"
// #include <netdb.h>
// #include <sys/poll.h>

// /**
// Represents all shared state between threads
// Is aligned to 64 to minimize cache line bouncing
// */
// struct SharedState {
//     CheckpointManager checkpoint_manager;
// };

// ////////////////////////// crawler worker threads //////////////////////////////////
// struct CrawlerThreadArgs {
//     int tid;
//     const Config config;
//     SharedState &shared_state;
// };

// void *crawlerThread(void *arg);

// /////////////////////////////////////END////////////////////////////////////////////

// ///////////////// listening & handler threads from peers ///////////////////////////

// bool recvAll(int fd, char *buf, size_t len);

// struct ReceiverArgs {
//     int listen_fd;
//     FrontierStore &frontier_store;
//     std::atomic<bool> &receiver_done;
// };

// struct PeerHandlerArgs {
//     int peer_fd;
//     FrontierStore &frontier_store;
// };

// void *peerHandlerThread(void *arg);
// void *receiverThread(void *arg);

// /////////////////////////////////////END////////////////////////////////////////////

// ///////////////////// thread to send to peer machines //////////////////////////////

// struct SenderArgs {
//     int target;
//     PeerHost peer;
//     SharedState &shared_state;
// };

// bool tryDrainRemoteBucket(SelectionQueues &queues, int target, const PeerHost &peer);
// // persistent sender thread: waits for wakeup signal, then connects and drains remote bucket
// void *senderThread(void *arg);
