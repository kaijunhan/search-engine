#include "disk_queue.h"
#include <cassert>

DiskQueue::DiskQueue(const fs::path &path)
    : metadata(nullptr), data_folder(path), metadata_path(path / metadata_file), chunks() {
    if (!fs::exists(data_folder) || fs::is_regular_file(data_folder)) {
        throw std::runtime_error("Folder does not exist: " / path);
    }
    if (!fs::exists(metadata_path)) {
        // empty dir case
        createFile(0);
        chunks.emplace_back();
        initMetadata(true); // creates and mmaps metadata
        *metadata = {0, 1, 0, 0, 0};
        return;
    }
    // existing dir case
    initMetadata(false); // mmaps metadata
    auto getDirectoryEntryCount = [&](const fs::path &directory) {
        size_t count = 0;
        for (const auto &entry : fs::directory_iterator(directory)) {
            ++count;
        }
        return count;
    };
    const auto curr_chunk_count = metadata->num_created - metadata->num_deleted;
    assert(curr_chunk_count > 0); // at least 1 file is present even if 0 elems
    assert(curr_chunk_count == getDirectoryEntryCount(data_folder) - 1);
    chunks.resize(curr_chunk_count);
};

DiskQueue::~DiskQueue() {
    for (int i = 0; i < chunks.size(); ++i) {
        unmapRelativeChunk(i);
    }
}

void DiskQueue::push_back(const LinkData &data) {
    assert(chunks.size() > 0);
    char *end_chunk = getOrInitRelativeChunk(chunks.size() - 1);
    // end_chunk is valid now, so write
    const auto size = data.write(end_chunk + metadata->last_chunk_offset, end_chunk + FILESIZE);
    if (size == 0) {
        // change prev delim to end_delim
        end_chunk[metadata->last_chunk_offset - 1] = END_DELIM;
        createFile(metadata->num_created++);
        chunks.emplace_back();
        metadata->last_chunk_offset = 0;
        return push_back(data); // push_back to newly created end chunk
    }
    end_chunk[metadata->last_chunk_offset + size] = DELIM;
    metadata->last_chunk_offset += size + 1; // move 1 past delim
    metadata->size++;
}

LinkData DiskQueue::pop_front() {
    // ensure there is an elem inside
    assert(metadata->num_created > metadata->num_deleted);
    const char *start_chunk = getOrInitRelativeChunk(0);
    const char *start = start_chunk + metadata->first_chunk_offset;
    const char *curr = start;
    while (*curr != DELIM && *curr != END_DELIM) {
        curr++;
    }
    auto res = LinkData(start, curr - start);
    if (*curr == END_DELIM) {
        unmapRelativeChunk(0);
        deleteFile(metadata->num_deleted++);
        assert(metadata->num_deleted < metadata->num_created);
        metadata->first_chunk_offset = 0;
        chunks.pop_front();
    } else {
        metadata->first_chunk_offset += curr - start + 1; // move 1 past delim
    }
    metadata->size--;
    return res;
}
