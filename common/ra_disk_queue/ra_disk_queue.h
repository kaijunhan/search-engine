#pragma once
#include <cassert>
#include <cstdint>
#include <deque>
#include <fcntl.h>
#include <filesystem>
#include <span>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

struct LinkData {
    static constexpr auto MAX_URL_SIZE = 63;
    uint8_t dist_from_seed;
    char link[MAX_URL_SIZE];
};
static_assert(sizeof(LinkData) == 64);

namespace fs = std::filesystem;

/*
Handles reading & writing to disk in ascending chunks if enabled
*/
class RandomAccessDiskQueue {
  public:
    static constexpr auto FILEBLOCK_SIZE = 4096; // typical block size on linux
    static constexpr auto NUM_ENTRIES_PER_BLOCK = FILEBLOCK_SIZE / sizeof(LinkData);
    static constexpr auto NUM_BLOCKS_PER_FILE = 64; // arbitrary, less -> more chunk files created
    static constexpr auto NUM_ENTRIES_PER_FILE = NUM_ENTRIES_PER_BLOCK * NUM_BLOCKS_PER_FILE;
    static constexpr auto FILESIZE = FILEBLOCK_SIZE * NUM_BLOCKS_PER_FILE;

    /**
     * REQUIRES: path contains a valid folder structure (either empty, or previously init)
     */
    RandomAccessDiskQueue(const fs::path &path, bool enable_chunking);

    ~RandomAccessDiskQueue();

    RandomAccessDiskQueue(const RandomAccessDiskQueue &other) = delete;
    RandomAccessDiskQueue operator=(const RandomAccessDiskQueue &other) = delete;

    const LinkData &read(const uint32_t index);
    void push_back(const LinkData &data);
    LinkData pop_front();

  private:
    class SimpleFD {
      public:
        int fd;
        SimpleFD(const char *path, int flag, size_t size = 0) : fd(open(path, flag)) {
            if (fd == -1) {
                throw std::runtime_error("Failed to open or create file: " + std::string(path));
            }
            if (size != 0 && ftruncate(fd, FILESIZE) == -1) {
                throw std::runtime_error("Failed to set file size: " + std::string(path));
            }
        }
        ~SimpleFD() { close(fd); }
    };

    struct ChunkMetadata {
        uint32_t num_deleted, num_created;
        uint32_t first_chunk_index, last_chunk_index;
        bool is_chunking;
    };

    ChunkMetadata *metadata; // mmapped to metadata file
    const fs::path data_folder;
    const fs::path metadata_path;
    std::deque<std::span<LinkData>> chunks;                      // mmapped data
    static inline const fs::path metadata_file = "metadata.dat"; // to store persistant data

    inline std::span<LinkData> &getOrInitRelativeChunk(const uint32_t rel_chunk_num) {
        // NOTE: we disambiguate global and relative chunk number. Needed because we delete lower
        // chunks and remove from deque but we continue creating at the highest global seen chunk
        assert(rel_chunk_num >= 0 && rel_chunk_num < chunks.size());
        const auto global_chunk_num = rel_chunk_num + metadata->num_deleted;
        if (chunks[rel_chunk_num].data() == nullptr) {
            const auto path = getChunkFilename(global_chunk_num);
            SimpleFD file(path.c_str(), O_RDWR);
            void *mapped_region =
                mmap(nullptr, FILESIZE, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, 0);
            if (mapped_region == MAP_FAILED) {
                throw std::runtime_error("Failed to mmap file: " + path.string());
            }
            chunks[rel_chunk_num] =
                std::span<LinkData>(static_cast<LinkData *>(mapped_region), NUM_ENTRIES_PER_FILE);
        }
        return chunks[rel_chunk_num];
    }

    inline void unmapRelativeChunk(const uint32_t rel_chunk_num) {
        assert(rel_chunk_num >= 0 && rel_chunk_num < chunks.size());
        if (chunks[rel_chunk_num].data() != nullptr) {
            if (munmap(chunks[rel_chunk_num].data(), FILESIZE) == -1) {
                throw std::runtime_error("Failed to unmap memory for chunk: " +
                                         std::to_string(rel_chunk_num));
            }
            chunks[rel_chunk_num] = std::span<LinkData>(); // reset for safety
        }
    }

    inline void initMetadata() {
        const auto meta_filesize = sizeof(ChunkMetadata);
        SimpleFD file(metadata_path.c_str(), O_RDWR | O_CREAT, meta_filesize);
        void *mapped_region =
            mmap(nullptr, meta_filesize, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, 0);
        if (mapped_region == MAP_FAILED) {
            throw std::runtime_error("Failed to mmap metadata file");
        }
        metadata = static_cast<ChunkMetadata *>(mapped_region);
    }

    inline void createFile(const uint32_t global_chunk_num) {
        const auto path = getChunkFilename(global_chunk_num);
        SimpleFD file(path.c_str(), O_CREAT, FILESIZE);
    }

    inline void deleteFile(const uint32_t global_chunk_num) {
        const auto path = getChunkFilename(global_chunk_num);
        if (!fs::exists(path)) {
            throw std::runtime_error("File does not exist: " + path.string());
        }
        if (!fs::remove(path)) {
            throw std::runtime_error("Failed to delete file: " + path.string());
        }
    }

    inline fs::path getChunkFilename(const uint32_t global_chunk_num) const {
        std::ostringstream oss;
        oss << "chunk_" << std::setw(6) << std::setfill('0') << global_chunk_num << ".dat";
        return data_folder / oss.str();
    }
};
