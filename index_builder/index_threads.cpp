// #pragma once

// #include "index_threads.h"
// #include "checkpoint_manager.h"
// #include "disk_queue_viewer.h"
// #include "parsed_html_data.h"
// #include "spdlog/spdlog.h" //??

// void *CheckpointManager::readerThread(void *arg){
//     auto *args = reinterpret_cast<ReaderThreadArgs *>(arg);
//     auto tid = args->tid;
//     auto &shared = args->shared_state;
//     auto &cm = shared.checkpoint_manager;
//     delete args;

//     SPDLOG_INFO("[reader thread {}] started", tid);

//     Self::string path = cm.config.read_folder;
//     DiskQueueViewer<ParsedHTMLDataView> viewer(path);

//     // to start from a certain point
//     viewer.adv(cm.indices[tid].index);

//     while (!viewer.done()) {
//         auto entry = viewer.getNext();
//         if (!entry.has_value()) {
//             break;
//         }
//         cm.tiered_queues->emplace(entry);

//         // todo: checkpoint periodically to save state of queue
//     }
//     shared.active_readers--;
// }

// // TODO: finish the writer thread implementation by mirroring the addParsedPage
// void *CheckpointManager::writerThread(void *arg){
//     auto *args = reinterpret_cast<WriterThreadArgs *>(arg);
//     auto tid = args->tid;
//     auto &shared = args->shared_state;
//     auto &writer = args->writer;
//     auto &cm = shared.checkpoint_manager;
//     auto &index_writer = writer.index;
//     delete args;

//     SPDLOG_INFO("[writer thread {}] started", tid);

//     Self::string path = cm.config.write_folder;
//     FILE *f = fopen(path.cstr(), "wb");
//     if (!f) {
//         throw std::runtime_error(("Failed to open file: " + path).cstr());
//     }

//     // write
//     const auto curr_folder = path + "/" + cm.tier_folders[tid] + "/" +
//     Self::to_string(writer.curr_chunk_num); SPDLOG_INFO("[checkpoint_manager] writing chunk {}
//     for tier [{}] to {}", writer.curr_chunk_num, tier_folders[tid].cstr(), curr_folder.cstr());

//     // keep looping as long as there are active readers or html data to pull off the queue
//     while (shared.active_readers > 0 || cm.tiered_queues[tid].size()!=0) {
//         auto entry = cm.tiered_queues[tid].pull();

//         // fill up index data structure  - call insert  from indexchunkwriter um insertpost
//         (indexer 207)
//         // IndexChunkWriter index(cm.getNumLinksPerChunk()); // no. links per chunk from config

//         index_writer.insert(std::move(entry));
//         index_writer.write(path);
//     } // see add Parsed Page in checkpoint_manager.cpp - tessa
//     // when i write out i need to let kai know so he can checkpoint
//     // unless i can do the checkpointing myself
//     // u give me a func that does checkpointing

//     fclose(f);

//     // if this is the last writer
//     if(shared.active_writers.fetch_sub(1) == 1){
//         Self::LockGuard guard(shared.mutex);
//         shared.cv.broadcast(); // wake up main thread
//     }
// }

// /**
// vector<ChunkWriters>
//     struct alignas(64) ChunkWriters {
//         IndexChunkWriter index;
//         uint16_t curr_chunk_num; // curr index chunk number to write out

//         bool was_force_saved;

//         ChunkWriters(const Self::string &folder, uint32_t expected_num_links)
//             : index(expected_num_links), curr_chunk_num(0), was_force_saved(false) {}
//     };

// old way: vector<ChunkWriters> is the size of the number of tiers
// every thread that he spins up - as many as he wants
// each crawler thread would find out like which tier this page belongs to
// then it will index into the correct chunkwriter
// and then it will ask the chunkwriter to write out for it

// 5 instances of chunk writers, N threads will update the chunk

// new way:
// 5 threads will spin up a new chunk writer
// 5 threads, 5 chunk writers - reuse as necessary

// writerThreadArg has arg for Chunk Writer, which is specified in main

//  */