#pragma once

#include "checkpoint_manager.h"
#include "selection_queues.h"
#include "signals.h"
#include <netdb.h>
#include <sys/poll.h>

/**
Represents all shared state between threads
Is aligned to 64 to minimize cache line bouncing
*/
struct SharedState {
    CheckpointManager checkpoint_manager;
};

////////////////////////// indexer worker threads //////////////////////////////////
struct ReaderThreadArgs {
    int tid;
    SharedState &shared_state;
};

void *readerThread(void *arg);

struct WriterThreadArgs {
    int tid;
    SharedState &shared_state;
};

void *writerThread(void *arg);