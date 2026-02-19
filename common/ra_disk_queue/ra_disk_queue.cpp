#include "ra_disk_queue.h"
#include <cassert>

RandomAccessDiskQueue::RandomAccessDiskQueue(const fs::path &path, bool enable_chunking)
    : metadata(nullptr), data_folder(path), metadata_path(path / metadata_file), chunks() {
    if (!fs::exists(data_folder) || fs::is_regular_file(data_folder)) {
        throw std::runtime_error("Folder does not exist: " / path);
    }
    if (!fs::exists(metadata_path)) {
        // empty dir case
        assert(fs::directory_iterator(data_folder) == fs::end(fs::directory_iterator(data_folder)));
        createFile(0);
        initMetadata(); // creates and mmaps metadata
        *metadata = {0, 1, 0, 0, enable_chunking};
        return;
    }
    // existing dir case
    initMetadata(); // mmaps metadata
    auto getDirectoryEntryCount = [&](const fs::path &directory) {
        size_t count = 0;
        for (const auto &entry : fs::directory_iterator(directory)) {
            ++count;
        }
        return count;
    };
    const auto curr_chunk_count = metadata->num_created - metadata->num_deleted;
    assert(curr_chunk_count > 0);                     // at least 1 file is present even if 0 elems
    assert(metadata->is_chunking == enable_chunking); // ensure same type is initialized
    assert(curr_chunk_count == getDirectoryEntryCount(data_folder) - 1);
    chunks.resize(curr_chunk_count);
};

RandomAccessDiskQueue::~RandomAccessDiskQueue() {
    for (int i = 0; i < chunks.size(); ++i) {
        unmapRelativeChunk(i);
    }
}

const LinkData &RandomAccessDiskQueue::read(const uint32_t index) {
    const auto new_index = index + metadata->first_chunk_index; // offset
    const auto &chunk = getOrInitRelativeChunk(new_index / NUM_ENTRIES_PER_FILE);
    assert((new_index / NUM_ENTRIES_PER_FILE) < chunks.size() - 1 ||
           (new_index % NUM_ENTRIES_PER_FILE) < metadata->last_chunk_index);
    return chunk[new_index % NUM_ENTRIES_PER_FILE];
}

void RandomAccessDiskQueue::push_back(const LinkData &data) {
    auto &end_chunk = getOrInitRelativeChunk(chunks.size() - 1);
    // end_chunk is valid now, so write
    end_chunk[metadata->last_chunk_index++] = data;
    // add next file if needed
    if (metadata->is_chunking && metadata->last_chunk_index == NUM_ENTRIES_PER_FILE) {
        createFile(metadata->num_created++);
        metadata->last_chunk_index = 0;
        chunks.emplace_back(); // emplace empty to lazy load span
    }
}

LinkData RandomAccessDiskQueue::pop_front() {
    assert(metadata->num_created > metadata->num_deleted);
    const auto num_elems = NUM_ENTRIES_PER_FILE * (metadata->num_created - metadata->num_deleted) +
                           metadata->last_chunk_index - metadata->first_chunk_index;
    assert(num_elems > 0);
    auto &start_chunk = getOrInitRelativeChunk(0);
    auto res = start_chunk[metadata->first_chunk_index++];
    if (metadata->is_chunking && metadata->first_chunk_index == NUM_ENTRIES_PER_FILE) {
        unmapRelativeChunk(0);
        deleteFile(metadata->num_deleted++);
        assert(metadata->num_deleted < metadata->num_created);
        metadata->first_chunk_index = 0;
        chunks.pop_front();
    }
    return res;
}
