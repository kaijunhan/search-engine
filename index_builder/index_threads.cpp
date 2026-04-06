#include "index_threads.h"
#include "checkpoint_manager.h"
#include "disk_queue_viewer.h"
#include "index_config.h"
#include "indexer.h"
#include "lock.h"
#include "parsed_html_data.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <filesystem>
#include <stdexcept>
#include <sys/types.h>

void *CheckpointManager::indexThread(void *arg) {
    auto *args = reinterpret_cast<ThreadArgs *>(arg);
    auto tid = args->tid;
    auto &shared = args->shared_state;
    auto &cm = shared.checkpoint_manager;
    delete args;

    SPDLOG_INFO("[index thread {}] started", tid);

    while (true) {
        // gets the filepath for the bucket to read
        const auto &path = getBucketPath(cm.config.read_folder, tid, cm.read_indices[tid].file_num);

        if (!std::filesystem::exists(path.cstr()) ||
            !std::filesystem::is_regular_file(path.cstr())) {
            // no more files left to index for this bucket
            SPDLOG_INFO("[index thread {}] done finding files for the bucket {} -> stopped at path "
                        "not found: {}",
                        tid, tid, path.cstr());
            break;
        }

        SPDLOG_INFO("[index thread {}] started indexing filepath: {} ", tid, path.cstr());

        // initialize disk queue view of the file path
        DiskQueueViewer<ParsedHTMLDataView, uint32_t> viewer(path);

        // advance the pointer into a file by the offset file_index
        viewer.adv(cm.read_indices[tid].file_index);

        SPDLOG_INFO("[index thread {}] disk queue viewer opened for filepath: {}", tid,
                    path.cstr());

        while (!viewer.done()) {
            auto entry = viewer.getNext();
            if (!entry.has_value()) {
                break;
            }
            if (cm.write(tid, cm, entry.value())) {
                SPDLOG_INFO("[index thread {}] successfully wrote out a chunk for bucket {}", tid,
                            tid);
                if (cm.num_chunks_written.fetch_add(1) >= cm.config.num_chunks) [[unlikely]] {
                    // exit thread
                    shared.active_threads--;
                    shared.active_threads.notify_all();
                    return nullptr;
                }
            }
        }
        cm.read_indices[tid].file_num++;     // increment file_num
        cm.read_indices[tid].file_index = 0; // reset the file offset
    }
    SPDLOG_INFO("[index thread {}] done indexing", tid);

    // if this is the last writer
    shared.active_threads--;
    shared.active_threads.notify_all();
    return nullptr;
}

/**
    each ChunkWriter
        bloom filter (set size and fp)
        array of read indices for each reader -> BucketIndexNums
        checkpoint_indices[num_disc_buckets]

    writer thread will write out a chunk (consisting of 3 files) to the following directory path
    write_folder
    └── index folder
        └── tier_path folder
            └── chunk_number folder
                └── links.dat file
                └── anchor_text.dat file
                └── dict.dat file
*/

bool CheckpointManager::write(uint8_t tid, CheckpointManager &cm, ParsedHTMLDataView &view) {
    // TODO Kai: handle links that are considered discarded
    // TODO: create a IndexedLink first (use HTMLParsedDataView + DiscoveredLink)
    // note that we want to use the static scoring of IndexedLink since more info for that
    size_t tier_idx = static_cast<size_t>(view.data.getLinkTier());

    // acquire mutex on chunk_writer
    Self::LockGuard guard(writers[tier_idx].mutex);

    auto &chunk_writer = writers[tier_idx];
    auto &index_writer = chunk_writer.index;
    auto &writer_bloom = chunk_writer.curr_bloom;
    auto &tier_name = writers[tier_idx].tier_name;

    assert(tier_name == cm.tier_folders[tier_idx]);

    // check against bloom to see if there's a corresponding link
    auto &link = view.data.link;
    if (writer_bloom.contains(view.data.link)) {
        Self::LockGuard release(writers[tier_idx].mutex);
        return false; //* already in bloom, no need to write out
    }

    // not found in bloom -> so insert
    writer_bloom.insert(view.data.link);

    // index writer insert
    auto success = index_writer.insert(std::move(view));
    if (!success) [[unlikely]] {
        SPDLOG_ERROR("[index_threads - IndexChunkWriter]: failed to index [{}]",
                     Self::string(link).cstr());
        throw std::runtime_error(
            ("IndexChunkWriter failed to index a link: " + Self::string(link)).cstr());
    }

    chunk_writer.num_links_in_chunk++;

    // if not full we just exit
    if (chunk_writer.num_links_in_chunk != cm.config.num_links_per_chunk) [[likely]] {
        Self::LockGuard release(writers[tier_idx].mutex);
        return false; // no need to write out chunk to disk
    }

    assert(chunk_writer.num_links_in_chunk <= cm.config.num_links_per_chunk);

    // chunk is full
    auto chunk_num = chunk_writer.curr_chunk_num;
    SPDLOG_INFO("[index_threads] chunk {} is full for tier [{}]", chunk_num, tier_name.cstr());

    IndexChunkWriter local_index_writer = std::move(index_writer);
    Bloomfilter local_bloom = std::move(writer_bloom);

    writers[tier_idx].reset(cm.config);

    const auto curr_folder = writers[tid].getChunkFolderPath(cm.config.write_folder, chunk_num);

    // Release the mutex after saving a local copy and resetting ChunkWriter
    Self::LockGuard release(writers[tier_idx].mutex);

    checkAndCreateFolder(curr_folder);

    // save state of curr bloom and checkpoint indices, before writing to
    // disk
    chunk_writer.save(cm.config.write_folder);

    SPDLOG_INFO("[index_threads] writing chunk {} for tier [{}] to {}", chunk_num,
                tier_folders[tid].cstr(), curr_folder.cstr());

    // write to disk
    chunk_writer.index.write(curr_folder);

    SPDLOG_INFO("[index_threads] chunk {} for tier [{}] written, total chunks written: {} ",
                chunk_num, tier_folders[tid].cstr());

    return true;
}

const Self::string getBucketPath(const Self::string &curr_folder, uint8_t bucket_id,
                                 uint16_t file_num) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%u/pages/chunk_%06u.dat", bucket_id, file_num);
    return curr_folder + "/bucket_" + buf;
}

void checkAndCreateFolder(const Self::string &folder) {
    struct stat st;
    if (stat(folder.cstr(), &st) == 0) {
        throw std::runtime_error(
            ("Chunk folder already exists, cleanup from previous run failed: " + folder).cstr());
    }
    if (mkdir(folder.cstr(), 0755) != 0) {
        throw std::runtime_error(("Failed to create chunk folder: " + folder).cstr());
    }
}