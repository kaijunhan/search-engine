// #pragma once

// #include "checkpoint_manager.h"
// #include "config.h"
// #include "selection_queues.h"
// #include "signals.h"
// #include "lock.h"
// #include <netdb.h>
// #include <sys/poll.h>

// /**
// Represents all shared state between threads
// Is aligned to 64 to minimize cache line bouncing
// */
// struct SharedState {
//     CheckpointManager checkpoint_manager; // will have read_folder and tiered_queues
//     std::atomic<uint8_t> active_readers{num_reader_threads};
//     std::atomic<uint8_t> active_writers{num_writer_threads};
//     Self::Mutex mutex;
//     Self::CV cv;
// };

// ////////////////////////// indexer worker threads //////////////////////////////////
// struct ReaderThreadArgs {
//     int tid;
//     SharedState &shared_state;

//     ReaderThreadArgs(int t, SharedState& st) : tid(t), shared_state(st) {}
// };

// // use disk queue viewer
// // return parsed html data view
// /**
//  * call disk queue viewer with ParsedHTMLDataView as the inserted template
//  * pass read folder path into DQV
//  * call getNext repetitively - each time you push ParsedHTMLDataView object into the
//  tiered_queues using insertQueue
//  * keep going as long as theres stuff to pull from the disk_viewer

//  * checkpointmanager should checkpoint periodically to save the state of the queue and what not

<<<<<<< HEAD
//  */
// // void* CheckpointManager::readerThread(void *arg);

// struct WriterThreadArgs {
//     int tid;
//     SharedState &shared_state;
//     ChunkWriters writer;
=======
struct WriterThreadArgs {
    int tid;
    SharedState &shared_state; // access chunkwriter from here

    WriterThreadArgs(int t, SharedState &s) : tid(t), shared_state(s) {}
};
>>>>>>> 955350e189637d7167ef79940187f3bc98b5061d

//     WriterThreadArgs(int t, SharedState &st, ChunkWriters &cw) : tid(t), shared_state(st),
//     writer(cw) {}
// };

// /**
//  * save the subfolder name by appending link tier to the write_folder path e.g. write_folder +
//  tier_folders[tid] which would give something like "filepath/S_tier/"
//  * each writer thread writes out to its corresponding folder
//  * make sure to number each index chunk as well
//  */
// // void *writerThread(void *arg);