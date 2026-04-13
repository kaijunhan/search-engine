#include "index_threads.h"
#include "Common.h"
#include "checkpoint_manager.h"
#include "circular_buffer.h"
#include "config.h"
#include "disk_queue_viewer.h"
#include "hashset.h"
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
    // auto exit_thread = [&shared]() -> void * {
    //     shared.active_threads--;
    //     shared.active_threads.notify_all();
    //     return nullptr;
    // };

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
            cm.read_indices[tid].file_index++; // increment the logical file offset
            if (entry.value().titleWords.size() + entry.value().words.size() <
                min_number_words_in_html) {
                continue;
            }

            const WriteResult result = cm.write(tid, entry.value());

            if (result == WriteResult::Stop) {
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

void calculateStaticRank(ParsedHTMLDataView &view, IndexedLink &link) {
    const uint32_t body_words = static_cast<uint32_t>(view.words.size());
    const uint32_t title_words = static_cast<uint32_t>(view.titleWords.size());
    const uint32_t total_words = body_words + title_words;

    link.data = StaticRankingData{
        .packed = view.data.data->packed,
        .desc_length = static_cast<uint8_t>(body_words),
        .title_length = static_cast<uint8_t>(title_words),
        .num_incoming_links = 0,
        .num_outgoing_links = 0,
        .num_header_tags = view.num_header_tags,
        .gzip_to_original_ratio = (static_cast<float>(view.gzip_size) / view.html_len),
        .HTML_to_words_ratio = static_cast<float>(static_cast<double>(view.html_len) / total_words),
        .unique_to_total_words_ratio = 0,
        .two_shingle_score = 0,
        .three_shingle_score = 0,
    };
    auto &static_data = link.data;
    assert(total_words >= min_number_words_in_html);

    Self::HashSet<Self::string_view> unique_words(
        [](const Self::string_view &a, const Self::string_view &b) { return a == b; },
        [](const Self::string_view &key) { return strHash(key); }, 2048);
    Self::HashTable<uint64_t, float> two_shingles_map([](const uint64_t a, const uint64_t b) { return a == b; },
                                     [](const uint64_t key) { return key; },
                                     (title_words == 0 ? 1 : title_words) * 2 * 1.5);
    Self::HashTable<uint64_t, float> three_shingles_map([](const uint64_t a, const uint64_t b) { return a == b; },
                                     [](const uint64_t key) { return key; },
                                     (title_words == 0 ? 1 : title_words) * 2 * 1.5);
    StackCircularBuffer<uint64_t, 3> sliding_window;

    // assumes vec.size() >= 2
    // calls callback() on every 2/3-shingles of vec & adds to unique_words
    const auto processShinglesAndUniqueWords =
        [&](const Self::vector<Self::string_view> &vec,
            const std::function<void(uint64_t)> two_shingle_callback,
            const std::function<void(uint64_t)> three_shingle_callback) {
            unique_words.insert(vec[0]);
            unique_words.insert(vec[1]);

            sliding_window.push(strHash(vec[0]));
            sliding_window.push(strHash(vec[1]));
            for (auto i = 2; i < vec.size(); ++i) {
                const auto &word = vec[i];
                unique_words.insert(word);
                sliding_window.push(strHash(word));

                // get the 2-shingles hash
                auto combined = sliding_window[0];
                hash_combine(combined, sliding_window[1]);
                two_shingle_callback(combined);

                // get 3-shingles hash
                hash_combine(combined, sliding_window[2]);
                three_shingle_callback(combined);

                sliding_window.pop();
            }
            // we missed the last 2-shingle hash
            hash_combine(sliding_window[0], sliding_window[1]);
            two_shingle_callback(sliding_window[0]);
        };
    if (view.titleWords.size() >= 2) {
        processShinglesAndUniqueWords(
            view.titleWords, 
            [&](uint64_t shingle) {
                two_shingles_map[shingle] = 0;
            },
            [&](uint64_t shingle) {
                three_shingles_map[shingle] = 0;
            });
    } else {
        for (auto i = 0; i < view.titleWords.size(); ++i) {
            unique_words.insert(view.titleWords[i]);
        }
    }
    sliding_window.clear();
    // will always have min_number_words_in_html
    processShinglesAndUniqueWords(
        view.words,
        [&](uint64_t shingle) {
            if (two_shingles_map.Find(shingle)) {
                two_shingles_map[shingle] = std::min(two_shingles_map[shingle] + 1, MAX_TWO_SHINGLE_SCORE);
            }
        },
        [&](uint64_t shingle) {
            if (three_shingles_map.Find(shingle)) {
                three_shingles_map[shingle] = std::min(three_shingles_map[shingle] + 1, MAX_THREE_SHINGLE_SCORE);
            }
        });

    for(auto it : two_shingles_map) {
        static_data.two_shingle_score += it.value;
    }
    for(auto it : three_shingles_map) {
        static_data.three_shingle_score += it.value;
    }

    static_data.two_shingle_score = static_data.two_shingle_score / (two_shingles_map.size() * MAX_TWO_SHINGLE_SCORE);
    static_data.three_shingle_score = static_data.three_shingle_score / (three_shingles_map.size() * MAX_THREE_SHINGLE_SCORE);

    static_data.unique_to_total_words_ratio =
        static_cast<float>(unique_words.size()) / static_cast<float>(total_words);
}

size_t getTierIdx(uint8_t tid, IndexedLink &link) {
    const LinkTierList tier = link.getLinkTier();
    if (tier == LinkTierList::Discard) {
        SPDLOG_INFO("[index thread {}] discarding link [{}] when getting tier", tid,
                    link.link.cstr());
        return SIZE_MAX;
    } // TODO: uncomment out when not testing
    size_t tier_idx = static_cast<size_t>(tier);
    // tier_idx = 0; // TODO: comment this out when not testing test_indexer_concurrent
    // tier_idx = tid; // TODO: comment this out when not running test_indexer
    return tier_idx;
}

WriteResult CheckpointManager::write(uint8_t tid, ParsedHTMLDataView &view) {
    assert(tid < num_index_threads);
    IndexedLink indexed_link{};
    indexed_link.link = view.data.link;
    calculateStaticRank(view, indexed_link);

    size_t tier_idx = getTierIdx(tid, indexed_link);
    if (tier_idx == SIZE_MAX)
        return WriteResult::NoFlush;

    auto &chunk_writer = writers[tier_idx];

    // acquire mutex on chunk_writer
    Self::LockGuard guard(chunk_writer.mutex);

    auto &index_writer = chunk_writer.index;
    auto &writer_bloom = chunk_writer.curr_bloom;
    auto &tier_name = chunk_writer.tier_name;

    // update checkpoint indices
    chunk_writer.checkpoint_indices[tid] = read_indices[tid];

    assert(tier_name == tier_folders[tier_idx]);

    // check against bloom to see if there's a corresponding link
    auto &link = view.data.link;
    if (writer_bloom.contains(view.data.link)) {
        return WriteResult::NoFlush; //* already in bloom, no need to write out
    }

    // not found in bloom -> so insert
    writer_bloom.insert(view.data.link);

    // index writer insert
    auto success = index_writer.insert(std::move(view), indexed_link);
    if (!success) [[unlikely]] {
        SPDLOG_ERROR("[index_threads - IndexChunkWriter]: failed to index [{}]",
                     Self::string(link).cstr());
        throw std::runtime_error(
            ("IndexChunkWriter failed to index a link: " + Self::string(link)).cstr());
    }

    chunk_writer.num_links_in_chunk++;

    // if not full we just exit
    if (chunk_writer.num_links_in_chunk != config.num_links_per_chunk) [[likely]] {
        return WriteResult::NoFlush; // no need to write out chunk to disk
    }

    assert(chunk_writer.num_links_in_chunk <= config.num_links_per_chunk);

    // get the original value of the num_chunks_written
    const uint32_t slot = num_chunks_written.fetch_add(1, std::memory_order_acq_rel);
    // if chunk_limit hit then just subtract and stop
    if (slot >= config.num_chunks) {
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

    return WriteResult::Flushed;
}

const Self::string getBucketPath(const Self::string &curr_folder, uint8_t bucket_id,
                                 uint16_t file_num) {
    char buf[32];
    // DiskQueue uses 7-digit chunk IDs (chunk_0000000.dat).
    snprintf(buf, sizeof(buf), "%u/pages/chunk_%07u.dat", bucket_id, file_num);
    return curr_folder + "/bucket_" + buf;
}
