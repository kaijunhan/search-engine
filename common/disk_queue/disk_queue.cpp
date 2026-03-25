#include "disk_queue.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <sys/mman.h>

DiskQueue::DiskQueue(const Self::string &path)
    : _size(0), metadata(nullptr), data_folder(path), metadata_path(path + "/" + metadata_file),
      chunks() {
    struct stat st;
    if (stat(data_folder.cstr(), &st) != 0 || S_ISREG(st.st_mode)) {
        throw std::runtime_error(("Folder does not exist: " + path).cstr());
    }

    const auto getDirectoryEntryCount = [&](const Self::string &directory) {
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

    const auto clearDirectory = [&](const Self::string &directory) {
        DIR *dir = opendir(directory.cstr());
        if (!dir)
            return;
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            Self::string name(entry->d_name);
            if (name == "." || name == "..")
                continue;
            std::remove((directory + "/" + name).cstr());
        }
        closedir(dir);
    };

    const auto initFromEmptyDir = [&]() {
        clearDirectory(data_folder);
        createFile(0);
        chunks.emplace();
        initMetadata(true); // creates and mmaps metadata
        *metadata = {0, 0, 1, AtomicPair{sizeof(SingleChunkMetadata), 0}};
        metadata->magic = MAGIC_NUM; // comitting write, this ensures that metadata is properly init
        if (msync(metadata, sizeof(ChunkMetadata), MS_SYNC) != 0) { // flush once
            throw std::runtime_error("msync failed");
        }
    };

    if (stat(metadata_path.cstr(), &st) != 0) {
        // no meta file found, start fresh
        initFromEmptyDir();
        return;
    }
    // existing dir case
    initMetadata(false); // mmaps metadata
    if (metadata->magic != MAGIC_NUM) {
        // corrupt metadata in this folder — delete it and start fresh
        munmap(metadata, sizeof(ChunkMetadata)); // unmap before deleting
        metadata = nullptr;
        if (std::remove(metadata_path.cstr()) != 0) {
            throw std::runtime_error(
                ("Failed to delete corrupt metadata: " + metadata_path).cstr());
        }
        initFromEmptyDir();
        return;
    }

    const auto curr_chunk_count = metadata->num_created - metadata->num_deleted;
    assert(curr_chunk_count > 0); // at least 1 file is present even if 0 elems
    const auto file_count = getDirectoryEntryCount(data_folder) - 1;
    if (file_count == curr_chunk_count + 1) {
        // crash restart has extra file from either delete not yet running, or create not yet
        // setting metadata
        const auto front_path = getChunkFilename(metadata->num_deleted - 1);
        struct stat front_st;
        if (stat(front_path.cstr(), &front_st) == 0) {
            // extra file is at the front — crashed after num_deleted++ but before deleteFile
            metadata->first_chunk_data = default_first_chunk_data;
            deleteFile(metadata->num_deleted - 1);
        } else {
            // extra file is at the back — crashed after createFile but before num_created++
            deleteFile(metadata->num_created);
        }
    } else {
        assert(file_count == curr_chunk_count);
    }
    chunks.resize(curr_chunk_count);

    // compute size
    for (uint32_t i = 0; i < curr_chunk_count; ++i) {
        const auto path = getChunkFilename(metadata->num_deleted + i);
        SimpleFD file(path);
        void *mapped_region = mmap(nullptr, sizeof(SingleChunkMetadata), PROT_READ | PROT_WRITE,
                                   MAP_SHARED, file.fd, 0);
        if (mapped_region == MAP_FAILED) {
            throw std::runtime_error(("Failed to mmap file: " + path).cstr());
        }
        const auto *header = reinterpret_cast<const SingleChunkMetadata *>(mapped_region);
        _size += header->data.second();
        munmap(mapped_region, sizeof(SingleChunkMetadata));
    }
    // decr number popped from first chunk
    _size -= metadata->first_chunk_data.second();
};

DiskQueue::~DiskQueue() {
    if (metadata != nullptr) {
        msync(metadata, sizeof(ChunkMetadata), MS_SYNC);
        munmap(metadata, sizeof(ChunkMetadata));
    }
    for (int i = 0; i < chunks.size(); ++i) {
        unmapRelativeChunk(i);
    }
}

void DiskQueue::push(const DiscoveredLink &data) {
    assert(chunks.size() > 0);
    char *end_chunk = getOrInitRelativeChunk(chunks.size() - 1);
    auto *end_chunk_header = reinterpret_cast<SingleChunkMetadata *>(end_chunk);

    const uint32_t size = data.encodingSize();
    const uint32_t total = sizeof(uint32_t) + size;
    const uint32_t end_offset = end_chunk_header->data.first();

    if (end_offset + total + sizeof(uint32_t) > FILESIZE) {
        createFile(metadata->num_created);
        metadata->num_created++; // committing write, without this the newly created last chunk may
                                 // get deleted
        chunks.emplace();
        return push(data);
    }
    memcpy(end_chunk + end_offset, &size, sizeof(uint32_t));
    data.write(end_chunk + end_offset + sizeof(uint32_t), end_chunk + FILESIZE);
    ++_size;

    // committing write
    end_chunk_header->data.write(end_offset + total, end_chunk_header->data.second() + 1);
}

DiscoveredLink DiskQueue::pop() {
    assert(metadata->num_created > metadata->num_deleted);
    char *start_chunk = getOrInitRelativeChunk(0);
    auto *start_chunk_header = reinterpret_cast<SingleChunkMetadata *>(start_chunk);
    const uint32_t start_offset = metadata->first_chunk_data.first();
    const uint32_t end_offset = start_chunk_header->data.first();

    if (start_offset >= end_offset) {
        unmapRelativeChunk(0);
        metadata->num_deleted++; // comitting write -> crash after this but before file deleted will
                                 // recover in constructor
        metadata->first_chunk_data = default_first_chunk_data;
        deleteFile(metadata->num_deleted - 1);
        assert(metadata->num_deleted < metadata->num_created);

        chunks.pop();
        return pop();
    }

    const char *start = start_chunk + start_offset;
    uint32_t entry_size;
    memcpy(&entry_size, start, sizeof(uint32_t));
    start += sizeof(uint32_t);
    auto res = DiscoveredLink::read(start, start + entry_size);
    --_size;

    // committing write
    metadata->first_chunk_data.write(start_offset + sizeof(uint32_t) + entry_size,
                                     metadata->first_chunk_data.second() + 1);
    return res;
}