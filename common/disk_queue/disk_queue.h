#pragma once
#include "../circular_buffer/circular_buffer.h"
#include "../string_lib/StringLib.h"
#include "disk_type.h"
#include "spdlog/spdlog.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/*
Handles reading & writing to disk in ascending chunks
*/
template <typename T, typename SizeType = uint8_t>
    requires DiskData<T, SizeType> // has read, write, dataEncoding
class DiskQueue {
  public:
    static constexpr uint32_t MAGIC_NUM = 0xDABEAB13;
    static constexpr auto FILEBLOCK_SIZE = 4096; // typical block size on linux in bytes
    static constexpr auto DEFAULT_FILESIZE = 4096;
    /**
     * REQUIRES: path contains a valid folder structure (either empty, or previously init)
     */
    DiskQueue(const Self::string &path, size_t num_blocks_per_file = DEFAULT_FILESIZE);

    ~DiskQueue();

    DiskQueue(const DiskQueue &other) = delete;
    DiskQueue operator=(const DiskQueue &other) = delete;

    bool push(const T &data, bool reclaim_mmap = true);
    T pop();
    size_t size() { return _size; }
    constexpr bool empty() { return _size == 0; };

    ChunkMetadata *metadata; // mmapped to metadata file

  private:
    const size_t NUM_BLOCKS_PER_FILE; // arbitrary, this creates 4 MiB files
    const size_t FILESIZE;
    size_t _size;
    const Self::string data_folder;
    const Self::string metadata_path;
    CircularBuffer<char *> chunks;                                   // mmapped data
    static inline const Self::string metadata_file = "metadata.dat"; // to store persistant data
    static inline const auto default_first_chunk_data = AtomicPair(sizeof(SingleChunkMetadata), 0);
    static inline const auto default_chunk_header = AtomicPair(sizeof(SingleChunkMetadata), 0);

    inline void resizeFile(const Self::string &path, size_t newSize) {
        if (truncate(path.cstr(), newSize) == -1) {
            throw std::runtime_error(("Failed to resize file: " + path).cstr());
        }
    }

    inline char *getOrInitRelativeChunk(const uint32_t rel_chunk_num) {
        // NOTE: we disambiguate global and relative chunk number. Needed because we delete lower
        // chunks and remove from deque but we continue creating at the highest global seen chunk
        assert(rel_chunk_num >= 0 && rel_chunk_num < chunks.size());
        const auto global_chunk_num = rel_chunk_num + metadata->num_deleted;
        if (chunks[rel_chunk_num] == nullptr) {
            const auto path = getChunkFilename(global_chunk_num);
            SimpleFD file(path);
            void *mapped_region =
                mmap(nullptr, FILESIZE, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, 0);
            if (mapped_region == MAP_FAILED) {
                throw std::runtime_error(("Failed to mmap file: " + path).cstr());
            }
            chunks[rel_chunk_num] = static_cast<char *>(mapped_region);
        }
        return chunks[rel_chunk_num];
    }

    inline void unmapRelativeChunk(const uint32_t rel_chunk_num) {
        assert(rel_chunk_num >= 0 && rel_chunk_num < chunks.size());
        if (chunks[rel_chunk_num] != nullptr) {
            msync(chunks[rel_chunk_num], FILESIZE, MS_SYNC);
            if (munmap(chunks[rel_chunk_num], FILESIZE) == -1) {
                throw std::runtime_error("Failed to unmap memory for chunk: " +
                                         std::to_string(rel_chunk_num));
            }
            chunks[rel_chunk_num] = nullptr; // reset for safety
        }
    }

    inline void initMetadata(bool first) {
        const auto meta_filesize = sizeof(ChunkMetadata);
        SimpleFD file(metadata_path);
        if (first) {
            resizeFile(metadata_path, meta_filesize);
        }
        void *mapped_region =
            mmap(nullptr, meta_filesize, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, 0);
        if (mapped_region == MAP_FAILED) {
            throw std::runtime_error("Failed to mmap metadata file");
        }
        metadata = static_cast<ChunkMetadata *>(mapped_region);
    }

    inline void createFile(const uint32_t global_chunk_num) {
        const auto path = getChunkFilename(global_chunk_num);
        SimpleFD file(path);
        resizeFile(path, FILESIZE);
        void *mapped_region = mmap(nullptr, sizeof(SingleChunkMetadata), PROT_READ | PROT_WRITE,
                                   MAP_SHARED, file.fd, 0);
        if (mapped_region == MAP_FAILED) {
            throw std::runtime_error("Failed to mmap metadata file");
        }
        SingleChunkMetadata *header = static_cast<SingleChunkMetadata *>(mapped_region);
        *header = {MAGIC_NUM, default_chunk_header};
        munmap(header, sizeof(SingleChunkMetadata));
    }

    inline void deleteFile(const uint32_t global_chunk_num) {
        const auto path = getChunkFilename(global_chunk_num);
        struct stat buffer;
        if (stat(path.cstr(), &buffer) != 0) {
            throw std::runtime_error(("File does not exist: " + path).cstr());
        }
        if (std::remove(path.cstr())) {
            throw std::runtime_error(("Failed to delete file: " + path).cstr());
        }
    }

    inline Self::string getChunkFilename(const uint32_t global_chunk_num) const {
        char filename[32];
        snprintf(filename, sizeof(filename), "chunk_%07u.dat", global_chunk_num);
        return data_folder + "/" + Self::string(filename);
    }
};

template <typename T, typename SizeType>
    requires DiskData<T, SizeType>
DiskQueue<T, SizeType>::DiskQueue(const Self::string &path, size_t num_blocks_per_file)
    : NUM_BLOCKS_PER_FILE(num_blocks_per_file), FILESIZE(NUM_BLOCKS_PER_FILE * FILEBLOCK_SIZE),
      _size(0), metadata(nullptr), data_folder(path), metadata_path(path + "/" + metadata_file),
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
    bool corrupt = false;
    if (stat(metadata_path.cstr(), &st) != 0 ||
        static_cast<size_t>(st.st_size) < sizeof(ChunkMetadata)) {
        corrupt = true;
    } else {
        initMetadata(false);
        if (metadata->magic != MAGIC_NUM)
            corrupt = true;
    }

    if (corrupt) {
        if (metadata) {
            munmap(metadata, sizeof(ChunkMetadata));
            metadata = nullptr;
        }
        std::remove(metadata_path.cstr());
        initFromEmptyDir();
        return;
    }

    if (metadata->num_created < metadata->num_deleted) {
        SPDLOG_ERROR("corrupt metadata: num_created={} < num_deleted={}, reinitializing",
                     metadata->num_created, metadata->num_deleted);
        munmap(metadata, sizeof(ChunkMetadata));
        metadata = nullptr;
        std::remove(metadata_path.cstr());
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
    } else if (file_count < curr_chunk_count) {
        SPDLOG_WARN("DiskQueue: file_count={} != chunk_count={}, reinitializing", file_count,
                    curr_chunk_count);
        munmap(metadata, sizeof(ChunkMetadata));
        metadata = nullptr;
        std::remove(metadata_path.cstr());
        initFromEmptyDir();
        return;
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

template <typename T, typename SizeType>
    requires DiskData<T, SizeType>
DiskQueue<T, SizeType>::~DiskQueue() {
    if (metadata != nullptr) {
        msync(metadata, sizeof(ChunkMetadata), MS_SYNC);
        munmap(metadata, sizeof(ChunkMetadata));
    }
    for (int i = 0; i < chunks.size(); ++i) {
        unmapRelativeChunk(i);
    }
}

template <typename T, typename SizeType>
    requires DiskData<T, SizeType>
bool DiskQueue<T, SizeType>::push(const T &data, bool reclaim_mmap) {
    assert(chunks.size() > 0);
    char *end_chunk = getOrInitRelativeChunk(chunks.size() - 1);
    auto *end_chunk_header = reinterpret_cast<SingleChunkMetadata *>(end_chunk);

    const SizeType size = data.encodingSize();
    const uint32_t total = sizeof(SizeType) + static_cast<uint32_t>(size);
    const uint32_t end_offset = end_chunk_header->data.first();

    if (end_offset + total > FILESIZE) {
        if (total > FILESIZE - sizeof(SingleChunkMetadata)) {
            return false; // record too large for any chunk
        }
        createFile(metadata->num_created);
        metadata->num_created++; // committing write, without this the newly created last chunk may
                                 // get deleted
        if (reclaim_mmap) {
            unmapRelativeChunk(chunks.size() - 1);
        }
        chunks.emplace();
        return push(data);
    }
    memcpy(end_chunk + end_offset, &size, sizeof(SizeType));
    const auto start = end_chunk + end_offset + sizeof(SizeType);
    assert(size == data.encodingSize());
    data.write(start, start + size);
    ++_size;

    // committing write
    end_chunk_header->data.write(end_offset + total, end_chunk_header->data.second() + 1);
    return true;
}

template <typename T, typename SizeType>
    requires DiskData<T, SizeType>
T DiskQueue<T, SizeType>::pop() {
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
    SizeType entry_size;
    memcpy(&entry_size, start, sizeof(SizeType));
    start += sizeof(SizeType);
    auto res = T::read(start, start + entry_size);
    --_size;

    // committing write
    metadata->first_chunk_data.write(start_offset + sizeof(SizeType) +
                                         static_cast<uint32_t>(entry_size),
                                     metadata->first_chunk_data.second() + 1);
    return res;
}