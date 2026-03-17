#include "disk_queue.h"
#include <cassert>
#include <cstring>
#include <dirent.h>

DiskQueue::DiskQueue(const std::string &path)
    : metadata(nullptr), data_folder(path), metadata_path(path + "/" + metadata_file), chunks() {
    struct stat st;
    if (stat(data_folder.c_str(), &st) != 0 || S_ISREG(st.st_mode)) {
        throw std::runtime_error("Folder does not exist: " + path);
    }
    if (stat(metadata_path.c_str(), &st) != 0) {
        // empty dir case
        createFile(0);
        chunks.emplace_back();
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
        throw std::runtime_error("Unexpected magic number for " + metadata_path +
                                 ", expected: " + std::to_string(MAGIC_NUM));
    }
    auto getDirectoryEntryCount = [&](const std::string &directory) {
        size_t count = 0;
        DIR *dir = opendir(directory.c_str());
        if (dir == nullptr) {
            throw std::runtime_error("Failed to open directory: " + directory);
        }
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (std::string(entry->d_name) == "." || std::string(entry->d_name) == "..") {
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

void DiskQueue::push_back(const LinkData &data) {
    assert(chunks.size() > 0);
    char *end_chunk = getOrInitRelativeChunk(chunks.size() - 1);

    const uint32_t size = data.encodingSize();
    const uint32_t total = sizeof(uint32_t) + size;

    // check if fits — 0 sentinel also needs sizeof(uint32_t) space for chunk boundary marker
    if (metadata->last_chunk_offset + total + sizeof(uint32_t) > FILESIZE) {
        // write 0 sentinel to mark end of chunk
        uint32_t sentinel = 0;
        memcpy(end_chunk + metadata->last_chunk_offset, &sentinel, sizeof(uint32_t));
        createFile(metadata->num_created++);
        chunks.emplace_back();
        metadata->last_chunk_offset = 0;
        return push_back(data);
    }
    // write size header then data
    memcpy(end_chunk + metadata->last_chunk_offset, &size, sizeof(uint32_t));
    data.write(end_chunk + metadata->last_chunk_offset + sizeof(uint32_t), end_chunk + FILESIZE);
    metadata->last_chunk_offset += total;
    metadata->size++;
}

LinkData DiskQueue::pop_front() {
    assert(metadata->num_created > metadata->num_deleted);
    const char *start_chunk = getOrInitRelativeChunk(0);
    const char *start = start_chunk + metadata->first_chunk_offset;

    uint32_t size;
    memcpy(&size, start, sizeof(uint32_t));

    if (size == 0) {
        // sentinel — move to next chunk
        unmapRelativeChunk(0);
        deleteFile(metadata->num_deleted++);
        metadata->first_chunk_offset = 0;
        chunks.pop_front();
        return pop_front(); // retry on new chunk
    }

    auto res = LinkData(start + sizeof(uint32_t), size);
    metadata->first_chunk_offset += sizeof(uint32_t) + size;
    metadata->size--;
    return res;
}