#include "disk_queue.h"
#include <cassert>
#include <cstring>
#include <dirent.h>

DiskQueue::DiskQueue(const Self::string &path)
    : metadata(nullptr), data_folder(path), metadata_path(path + "/" + metadata_file), chunks() {
    struct stat st;
    if (stat(data_folder.cstr(), &st) != 0 || S_ISREG(st.st_mode)) {
        throw std::runtime_error(("Folder does not exist: " + path).cstr());
    }
    if (stat(metadata_path.cstr(), &st) != 0) {
        // empty dir case
        createFile(0);
        chunks.emplace();
        initMetadata(true); // creates and mmaps metadata
        *metadata = {MAGIC_NUM, 0, 1, 0, 0, 0};
        if (msync(metadata, sizeof(ChunkMetadata), MS_SYNC) != 0) { // flush once
            throw std::runtime_error("msync failed");
        }
        return;
    }
    // existing dir case
    initMetadata(false); // mmaps metadata
    if (metadata->magic != MAGIC_NUM) {
        throw std::runtime_error(("Unexpected magic number for " + metadata_path +
                                  ", expected: " + Self::to_string(MAGIC_NUM))
                                     .cstr());
    }
    auto getDirectoryEntryCount = [&](const Self::string &directory) {
        size_t count = 0;
        DIR *dir = opendir(directory.cstr());
        if (dir == nullptr) {
            throw std::runtime_error(("Failed to open directory: " + directory).cstr());
        }
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (Self::string(entry->d_name) == "." || Self::string(entry->d_name) == "..") {
                continue;
            }
            ++count;
        }
        closedir(dir);
        return count;
    };
    const auto curr_chunk_count = metadata->num_created - metadata->num_deleted;
    assert(curr_chunk_count > 0); // at least 1 file is present even if 0 elems
    assert(curr_chunk_count == getDirectoryEntryCount(data_folder) - 1);
    chunks.resize(curr_chunk_count);
};

DiskQueue::~DiskQueue() {
    if (metadata != nullptr) {
        munmap(metadata, sizeof(ChunkMetadata));
    }
    for (int i = 0; i < chunks.size(); ++i) {
        unmapRelativeChunk(i);
    }
}

void DiskQueue::push(const LinkData &data) {
    assert(chunks.size() > 0);
    char *end_chunk = getOrInitRelativeChunk(chunks.size() - 1);

    const uint32_t size = data.encodingSize();
    const uint32_t total = sizeof(uint32_t) + size;

    if (metadata->last_chunk_offset + total + sizeof(uint32_t) > FILESIZE) {
        uint32_t sentinel = 0;
        memcpy(end_chunk + metadata->last_chunk_offset, &sentinel, sizeof(uint32_t));
        createFile(metadata->num_created++);
        chunks.emplace();
        metadata->last_chunk_offset = 0;
        return push(data);
    }
    memcpy(end_chunk + metadata->last_chunk_offset, &size, sizeof(uint32_t));
    data.write(end_chunk + metadata->last_chunk_offset + sizeof(uint32_t), end_chunk + FILESIZE);
    metadata->last_chunk_offset += total;
    metadata->size++;
}

LinkData DiskQueue::pop() {
    assert(metadata->num_created > metadata->num_deleted);
    const char *start_chunk = getOrInitRelativeChunk(0);
    const char *start = start_chunk + metadata->first_chunk_offset;

    uint32_t size;
    memcpy(&size, start, sizeof(uint32_t));

    if (size == 0) {
        unmapRelativeChunk(0);
        deleteFile(metadata->num_deleted++);
        assert(metadata->num_deleted < metadata->num_created);
        metadata->first_chunk_offset = 0;
        chunks.pop();
        return pop();
    }

    auto res = LinkData(start + sizeof(uint32_t), size);
    metadata->first_chunk_offset += sizeof(uint32_t) + size;
    metadata->size--;
    return res;
}