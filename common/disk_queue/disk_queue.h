#pragma once
#include "../circular_buffer/circular_buffer.h"
#include "../string_lib/StringLib.h"
#include "../types.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/*
Handles reading & writing to disk in ascending chunks
*/
class DiskQueue {
  public:
    static constexpr auto FILEBLOCK_SIZE = 4096;      // typical block size on linux in bytes
    static constexpr auto NUM_BLOCKS_PER_FILE = 1024; // arbitrary, this creates 4 MiB files
    static constexpr auto FILESIZE = FILEBLOCK_SIZE * NUM_BLOCKS_PER_FILE;
    static constexpr uint32_t MAGIC_NUM = 0xDABEAB13;

    /**
     * REQUIRES: path contains a valid folder structure (either empty, or previously init)
     */
    DiskQueue(const Self::string &path);

    ~DiskQueue();

    DiskQueue(const DiskQueue &other) = delete;
    DiskQueue operator=(const DiskQueue &other) = delete;

    void push(const DiscoveredLink &data);
    DiscoveredLink pop();
    size_t size() { return _size; }
    constexpr bool empty() { return _size == 0; };

    // we want the CPU to write 8 bytes at a time for this struct
    // this ensures proper checkpointing for the disk queue, i.e. a single 8 byte update to the mmap
    // region will happen tgt or not at all
    struct alignas(8) AtomicPair {
        uint64_t combined = 0;

        static uint64_t pack(uint32_t first, uint32_t second) {
            return ((uint64_t)second << 32) | first;
        }

        AtomicPair(uint32_t first, uint32_t second) : combined(pack(first, second)) {}

        void write(uint32_t first, uint32_t second) { combined = pack(first, second); }
        void write(const AtomicPair other) { combined = other.combined; }

        uint32_t first() const { return static_cast<uint32_t>(combined & 0xFFFFFFFF); }
        uint32_t second() const { return static_cast<uint32_t>(combined >> 32); }
    };
    static_assert(sizeof(AtomicPair) == 8, "AtomicPair must be 8 bytes");
    static_assert(alignof(AtomicPair) == 8, "AtomicPair must be 8-byte aligned");

    struct SingleChunkMetadata {
        uint32_t magic = MAGIC_NUM;
        AtomicPair data; // first = end_offset, second = num_pushes
    };
    static_assert(offsetof(SingleChunkMetadata, data) == 8, "data must be at offset 8");

    struct ChunkMetadata {
        uint32_t magic = MAGIC_NUM;
        uint32_t num_deleted, num_created;
        AtomicPair first_chunk_data; // first = start_offset, second = num_pops
    };

    static_assert(offsetof(ChunkMetadata, first_chunk_data) == 16, "data must be at offset 16");

    ChunkMetadata *metadata; // mmapped to metadata file

  private:
    class SimpleFD {
      public:
        int fd;
        SimpleFD(const Self::string &path)
            : fd(open(path.cstr(), O_RDWR | O_CREAT, S_IRUSR | S_IWUSR)) {
            if (fd == -1) {
                throw std::runtime_error(("Failed to open or create file: " + path).cstr());
            }
        }
        ~SimpleFD() { close(fd); }
    };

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
        snprintf(filename, sizeof(filename), "chunk_%06u.dat", global_chunk_num);
        return data_folder + "/" + Self::string(filename);
    }
};
