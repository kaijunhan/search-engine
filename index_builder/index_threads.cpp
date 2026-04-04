#pragma once

#include "index_threads.h"
#include "checkpoint_manager.h"
#include "config.h" // for bloom_filter_fp_rate
#include "disk_queue_viewer.h"
#include "parsed_html_data.h"
#include "spdlog/spdlog.h" //??

void *CheckpointManager::readerThread(void *arg) {
    auto *args = reinterpret_cast<ReaderThreadArgs *>(arg);
    auto tid = args->tid;
    auto &shared = args->shared_state;
    auto &cm = shared.checkpoint_manager;
    delete args;

    SPDLOG_INFO("[reader thread {}] started", tid);

    Self::string path = cm.config.read_folder;
    DiskQueueViewer<ParsedHTMLDataView> viewer(path);

    // to start from a certain point
    viewer.adv(cm.read_indices[tid].index);

    while (!viewer.done()) {
        auto entry = viewer.getNext();
        if (!entry.has_value()) {
            break;
        }
        cm.tiered_queues->emplace(entry);

        // todo: checkpoint periodically to save state of queue
    }
    shared.active_readers--;
}

/**
    each writer thread
        bloom filter (set size and fp) => goes into checkpoint manager
        array of read indices for each reader -> BucketIndexNums
    checkpoint_indices[num_disc_buckets] => thread-local WriterThreadArgs

    √ when writer thread pulls a new link from the tiered_queues, check it against the bloom filter
   to see if there's already a corresponding link in there √
    - if the link passes the bloom filter and is saved into the index, make sure to update the
   thread-local read_indices in WriterThreadArgs and add it into the bloom filter
    - upon a write of an index chunk -> write out the bloom filter to disk plus write out the array of
    read indices

    writer thread will write out a chunk (consisting of 3 files) to the following directory path 
    write_folder
    └── index folder
        └── tier_path folder
            └── chunk_number folder
                └── links.dat file
                └── anchor_text.dat file
                └── dict.dat file
*/

// TODO: finish the writer thread implementation by mirroring the addParsedPage
void *CheckpointManager::writerThread(void *arg) {
    auto *args = reinterpret_cast<WriterThreadArgs *>(arg);
    auto tid = args->tid;
    auto &shared = args->shared_state;
    // auto &writer = args->writer;
    auto &cm = shared.checkpoint_manager;
    auto &chunk_writer = cm.writers[tid];
    auto &index_writer = cm.writers[tid].index;
    auto &writer_bloom = cm.writers[tid].curr_bloom;
    delete args;

    SPDLOG_INFO("[writer thread {}] started", tid);

    // init bloom filter for checkpointing
    // bloom_filter_fp_rate is set in config.h
    //! what should num_bloom_obj be
    // writer_bloom = Bloomfilter(num_bloom_obj, bloom_filter_fp_rate);

    // get and prep write folder
    Self::string path = cm.config.write_folder;
    FILE *f = fopen(path.cstr(), "wb");
    if (!f) {
        throw std::runtime_error(("Failed to open file: " + path).cstr());
    }

    // keep looping as long as there are active readers or html data to pull off tiered_queues
    while (shared.active_readers > 0 || cm.tiered_queues[tid].size()!=0) {
        auto entry = cm.tiered_queues[tid].pull();
        auto &view = entry.data_view;
        
        // check against bloom to see if there's a corresponding link
        auto &link = view.data.link;
        if (writer_bloom.contains(view.data.link)) { //! should be taking link i hope
            continue; //* already in bloom, skip all this
        }
        
        // not found in bloom
        writer_bloom.insert(view.data.link);
        cm.writers.checkpoint_indices[entry.bucket_id].index = entry.read_index; 

        // index writer insert 
        auto success = index_writer.insert(std::move(entry.data_view));
        if (!success) [[unlikely]] {
            SPDLOG_ERROR("[checkpoint_manager]: failed to index [{}]", link.cstr());
            continue; //! used to be return WorkerAction::Continue;
        }
        
        ++chunk_writer.num_links_in_chunk; //? do i handle this here
        
        // if full we write it out to disk
        if (chunk_writer.num_links_in_chunk == config.num_links_per_chunk ) [[unlikely]] { //! index is full - chunk_writer.num_links_indexed = ?
            chunk_writer.num_links_in_chunk = 0; // prolly don't need to though ,since it's per thread
            const auto chunk_num = chunk_writer.curr_chunk_num++;
            auto local_writer = std::move(index_writer);
            auto local_bloom = std::move(writer_bloom);
            index_writer = IndexChunkWriter(chunk_writer.num_links_in_chunk);
            writer_bloom = Bloomfilter(num_bloom_obj, bloom_filter_fp_rate);

            // path to write to
            const auto curr_folder = path + "/" + cm.tier_folders[tid] + "/" + Self::to_string(chunk_num); 
            SPDLOG_INFO("[checkpoint_manager] writing chunk {} for tier [{}] to {}", chunk_num, tier_folders[tid].cstr(), curr_folder.cstr());
            
            // create folder first 
            checkAndCreateFolder(curr_folder);

            // chunk is full - save state of curr bloom and checkpoint indices, before writing to disk 
            chunk_writer.save();

            // write to disk
            local_bloom.write(curr_folder + "/" + bloom_name);
            local_writer.write(curr_folder);
            SPDLOG_INFO("[checkpoint_manager] chunk {} for tier [{}] written, total chunks written: {} ", 
                        chunk_num, tier_folders[tid].cstr(), num_chunks_written.load(std::memory_order_relaxed) + 1);
                
            // if the writer thread has already written out a specified number of chunks then it will quit 
            auto prev = num_chunks_written.fetch_add(1, std::memory_order_release);
            if (prev == config.num_chunks - 1) [[unlikely]] {
                break; 
            }
        }
    }

    fclose(f);

    // if this is the last writer
    if(shared.active_writers.fetch_sub(1) == 1){
        Self::LockGuard guard(shared.mutex);
        shared.cv.broadcast(); // wake up main thread
    }
}

/**
vector<ChunkWriters>
    struct alignas(64) ChunkWriters {
        IndexChunkWriter index;
        uint16_t curr_chunk_num; // curr index chunk number to write out

        bool was_force_saved;

        ChunkWriters(const Self::string &folder, uint32_t expected_num_links)
            : index(expected_num_links), curr_chunk_num(0), was_force_saved(false) {}
    };

old way: vector<ChunkWriters> is the size of the number of tiers
every thread that he spins up - as many as he wants
each crawler thread would find out like which tier this page belongs to
then it will index into the correct chunkwriter
and then it will ask the chunkwriter to write out for it

5 instances of chunk writers, N threads will update the chunk


new way:
5 threads will spin up a new chunk writer
5 threads, 5 chunk writers - reuse as necessary
N chunks

writerThreadArg has arg for Chunk Writer, which is specified in main

 */