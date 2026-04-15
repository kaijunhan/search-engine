#include "index_threads.h"
#include "Common.h"
#include "StringLib.h"
#include "checkpoint_manager.h"
#include "circular_buffer.h"
#include "config.h"
#include "disk_queue_viewer.h"
#include "gzip.h"
#include "hashset.h"
#include "index_config.h"
#include "indexer.h"
#include "link_data.h"
#include "lock.h"
#include "parsed_html_data.h"
#include "safe_parser.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <spdlog/fmt/ostr.h>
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
            
            if (cm.shutdown_signal.load(std::memory_order_acquire)) [[unlikely]] {
                shared.active_threads--;
                shared.active_threads.notify_all();
                return nullptr;
            }

            cm.read_indices[tid].file_index++; // increment the logical file offset
            if (entry.value().titleWords.size() + entry.value().words.size() <
                min_number_words_in_html) {
                continue;
            }

            // use a reference
            auto &normalized = entry.value().data.link;
            while (normalized.size() && normalized[normalized.size() - 1] == '/') {
                // remove all trailing slashes
                normalized = Self::string_view(normalized.data(), normalized.size() - 1);
            }

            const WriteResult result = cm.write(tid, entry.value());

            if (result == WriteResult::Stop || cm.shutdown_signal.load(std::memory_order_acquire)) [[unlikely]] {
                shared.active_threads--;
                shared.active_threads.notify_all();
                return nullptr;
            }

            if (result == WriteResult::Flushed) {
                SPDLOG_INFO("[index thread {}] successfully wrote out a chunk", tid);
            }

            // WriteResult::NoFlush means can continue
        }
        cm.read_indices[tid].file_num++;     // increment file_num
        cm.read_indices[tid].file_index = 0; // reset the file offset
    }
    SPDLOG_INFO("[index thread {}] done indexing", tid);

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

size_t getTierIdx(uint8_t tid, IndexedLink &link) {
    const LinkTierList tier = link.getLinkTier();
    // if (tier == LinkTierList::Discard) {
    //     SPDLOG_INFO("[index thread {}] discarding link [{}] when getting tier", tid,
    //                 link.link.cstr());
    //     return SIZE_MAX;
    // } // unused for now
    size_t tier_idx = static_cast<size_t>(tier);
    // tier_idx = 0; // TODO: make sure this is commented out when not testing
    // test_indexer_concurrent tier_idx = tid; // TODO: make sure this is commented out when not
    // running test_indexer
    return tier_idx;
}

WriteResult CheckpointManager::write(uint8_t tid, const ParsedHTMLDataView &view) {
    assert(tid < num_index_threads);

    docs_total.fetch_add(1, std::memory_order_relaxed);

    SafeParser parser(view, min_number_words_in_html);

    if (!parser.valid) {
        return WriteResult::NoFlush;
    }

    // Uncomment this if you want SRD details. Num incoming links is 0 at this point
    // SPDLOG_DEBUG("static ranking: {}", fmt::streamed(indexed_link));

    size_t tier_idx = getTierIdx(tid, parser.link);
    if (tier_idx == SIZE_MAX)
        return WriteResult::NoFlush;

    auto &chunk_writer = writers[tier_idx];

    // acquire mutex on chunk_writer
    Self::LockGuard guard(chunk_writer.mutex);
    if (shutdown_signal.load(std::memory_order_acquire)) [[unlikely]] {
        return WriteResult::Stop;
    }

    auto &index_writer = chunk_writer.index;
    auto &writer_bloom = chunk_writer.curr_bloom;
    auto &tier_name = chunk_writer.tier_name;
    auto &shingle_cache = chunk_writer.min_shingles_cache;

    // update checkpoint indices
    chunk_writer.checkpoint_indices[tid] = read_indices[tid];

    assert(tier_name == tier_folders[tier_idx]);

    // check against bloom to see if there's a corresponding link
    auto link = parser.link.link; // copy here since we need for logging
    if (writer_bloom.contains(link)) {
        return WriteResult::NoFlush; //* already in bloom, no need to write out
    }

    // not found in bloom -> so insert
    writer_bloom.insert(link);

    // check shingle cache if known
    if (shingle_cache.contains(view.min_shingles_hash)) {
        return WriteResult::NoFlush; // alrdy a similar page added
    }

    shingle_cache.insert(view.min_shingles_hash);

    // index writer insert
    auto success = index_writer.insert(std::move(parser));
    if (!success) [[unlikely]] {
        docs_rejected.fetch_add(1, std::memory_order_relaxed);
        SPDLOG_DEBUG("[index_threads - IndexChunkWriter]: rejecting link [{}]",
                     Self::string(link).cstr());
        return WriteResult::NoFlush;
    }

    chunk_writer.num_links_in_chunk++;

    // if not full we just exit
    if (chunk_writer.num_links_in_chunk < config.num_links_per_chunk) [[likely]] {
        return WriteResult::NoFlush; // no need to write out chunk to disk
    }

    assert(chunk_writer.num_links_in_chunk == config.num_links_per_chunk);

    // get the original value of the num_chunks_written
    const uint32_t slot = num_chunks_written.fetch_add(1, std::memory_order_acq_rel);
    // if chunk_limit hit then just subtract and stop
    if (slot >= config.num_chunks) [[unlikely]] {
        // TODO Kai: should we just write out the chunk here since we have it alrdy?
        // also right now this means that the stop happens after num_chunks + 1
        shutdown_signal.store(true, std::memory_order_release);
        num_chunks_written.fetch_sub(1, std::memory_order_acq_rel);
        return WriteResult::Stop;
    }

    // chunk is full
    const auto chunk_num = chunk_writer.curr_chunk_num;
    SPDLOG_INFO("[index_threads] chunk {} is full for tier [{}]", chunk_num, tier_name.cstr());

    IndexChunkWriter local_index_writer = std::move(index_writer);
    Bloomfilter local_bloom = std::move(writer_bloom);
    BucketIndexNums local_indices[num_disc_buckets];
    for (auto i = 0; i < num_disc_buckets; i++) {
        local_indices[i] = chunk_writer.checkpoint_indices[i];
    }

    chunk_writer.reset(config);
    // Release the mutex after saving a local copy and resetting ChunkWriter
    guard.unlock();

    const auto &curr_folder = chunk_writer.getChunkFolderPath(config.write_folder, chunk_num);

    checkAndCreateFolder(curr_folder);

    // save state of curr bloom and checkpoint indices, before writing to
    // disk
    save_chunk_metadata(curr_folder, tier_name, local_bloom, local_indices);

    SPDLOG_INFO("[index_threads] thread {} writing chunk {} for tier [{}] to {}", tid, chunk_num,
                tier_name.cstr(), curr_folder.cstr());

    // write to disk -> committing write
    local_index_writer.write(curr_folder);

    SPDLOG_INFO("[index_threads] thread {} has written chunk {} for tier [{}] to {}", tid,
                chunk_num, tier_name.cstr(), curr_folder.cstr());
    logSafeCreateStats();
    logDocsRejectedStats();

    return WriteResult::Flushed;
}

const Self::string getBucketPath(const Self::string &curr_folder, uint8_t bucket_id,
                                 uint16_t file_num) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%u/pages/chunk_%07u.dat", bucket_id, file_num);
    return curr_folder + "/bucket_" + buf;
}
