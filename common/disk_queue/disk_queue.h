#pragma once
#include "../types.h"
#include <cassert>
#include <cstdint>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

template <class T>
class CircularBuffer {
  public:
    static constexpr auto START_CAPACITY = 32;

    CircularBuffer(uint32_t initial_capacity)
        : front(0), back(0), capacity(initial_capacity), _size(0) {
        buffer = new T[capacity];
    }

    CircularBuffer() : CircularBuffer(START_CAPACITY) {};

    ~CircularBuffer() { delete[] buffer; }

    inline size_t size() const { return _size; }

    T &operator[](uint32_t index) {
        assert(index < _size); // Ensure index is within bounds
        return buffer[(front + index) % capacity];
    }

    void resize(uint32_t new_size) {
        if (new_size == _size) {
            return;
        }
        if (new_size < _size) {
            _size = new_size;
            back = (front + _size) % capacity;
        } else {
            if (new_size > capacity) {
                doubleBufferCapacity();
            }
            for (uint32_t i = _size; i < new_size; ++i) {
                buffer[(front + i) % capacity] = T();
            }
            _size = new_size;
            back = (front + _size) % capacity;
        }
    }

    template <typename... Args>
    void emplace_back(Args &&...args) {
        if (_size == capacity) {
            doubleBufferCapacity();
        }
        buffer[back] = T(std::forward<Args>(args)...);
        back = (back + 1) % capacity;
        ++_size;
    }

    void pop_front() {
        if (_size == 0) {
            throw std::runtime_error("Cannot pop from an empty buffer");
        }
        buffer[front].~T();
        front = (front + 1) % capacity;
        --_size;
    }

  private:
    uint32_t front, back;
    uint32_t capacity, _size;
    T *buffer;

    inline void doubleBufferCapacity() {
        capacity *= 2;
        T *new_buffer = new T[capacity];
        for (uint32_t i = 0; i < _size; ++i) {
            new_buffer[i] = std::move(buffer[(front + i) % capacity]);
        }
        delete[] buffer;
        buffer = new_buffer;
        front = 0;
        back = _size;
    }
};

/*
Handles reading & writing to disk in ascending chunks
*/
class DiskQueue {
  public:
    static constexpr auto FILEBLOCK_SIZE = 4096;   // typical block size on linux in bytes
    static constexpr auto NUM_BLOCKS_PER_FILE = 1; // arbitrary, less -> more chunk files created
    static constexpr auto FILESIZE = FILEBLOCK_SIZE * NUM_BLOCKS_PER_FILE;
    static constexpr auto END_DELIM = '\n';
    static constexpr auto DELIM = ' ';
    static constexpr uint32_t MAGIC_NUM = 0xDABEAB13;

    /**
     * REQUIRES: path contains a valid folder structure (either empty, or previously init)
     */
    DiskQueue(const std::string &path);

    ~DiskQueue();

    DiskQueue(const DiskQueue &other) = delete;
    DiskQueue operator=(const DiskQueue &other) = delete;

    void push_back(const LinkData &data);
    LinkData pop_front();
    constexpr size_t size() { return metadata->size; }

  private:
    class SimpleFD {
      public:
        int fd;
        SimpleFD(const std::string &path)
            : fd(open(path.c_str(), O_RDWR | O_CREAT, S_IRUSR | S_IWUSR)) {
            if (fd == -1) {
                throw std::runtime_error("Failed to open or create file: " + path);
            }
        }
        ~SimpleFD() { close(fd); }
    };

    struct ChunkMetadata {
        uint32_t magic = MAGIC_NUM;
        uint32_t num_deleted, num_created;
        uint32_t first_chunk_offset, last_chunk_offset;
        size_t size;
    };

    ChunkMetadata *metadata; // mmapped to metadata file
    const std::string data_folder;
    const std::string metadata_path;
    CircularBuffer<char *> chunks;                                  // mmapped data
    static inline const std::string metadata_file = "metadata.dat"; // to store persistant data

    inline void resizeFile(const std::string &path, size_t newSize) {
        if (truncate(path.c_str(), newSize) == -1) {
            throw std::runtime_error("Failed to resize file: " + path);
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
                throw std::runtime_error("Failed to mmap file: " + path);
            }
            chunks[rel_chunk_num] = static_cast<char *>(mapped_region);
        }
        return chunks[rel_chunk_num];
    }

    inline void unmapRelativeChunk(const uint32_t rel_chunk_num) {
        assert(rel_chunk_num >= 0 && rel_chunk_num < chunks.size());
        if (chunks[rel_chunk_num] != nullptr) {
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
    }

    inline void deleteFile(const uint32_t global_chunk_num) {
        const auto path = getChunkFilename(global_chunk_num);
        struct stat buffer;
        if (stat(path.c_str(), &buffer) != 0) {
            throw std::runtime_error("File does not exist: " + path);
        }
        if (std::remove(path.c_str())) {
            throw std::runtime_error("Failed to delete file: " + path);
        }
    }

    inline std::string getChunkFilename(const uint32_t global_chunk_num) const {
        static char filename[32];
        snprintf(filename, sizeof(filename), "chunk_%06u.dat", global_chunk_num);
        return data_folder + "/" + std::string(filename);
    }
};
