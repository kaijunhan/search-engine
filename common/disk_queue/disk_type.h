#pragma once
#include "../string_lib/StringLib.h"
#include <concepts>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>

template <typename T, typename SizeType>
concept DiskReadableData = requires(const char *buf, const char *end) {
    { T::read(buf, end) } -> std::same_as<T>;
};

template <typename T, typename SizeType>
concept DiskData = DiskReadableData<T, SizeType> &&
                   requires(const T data, const char *buf, char *out, const char *end) {
                       { T::read(buf, end) } -> std::same_as<T>;
                       { data.write(out, end) } -> std::same_as<SizeType>;
                       { data.encodingSize() } -> std::same_as<SizeType>;
                   };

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

struct SingleChunkMetadata {
    uint32_t magic;
    AtomicPair data; // first = end_offset, second = num_pushes
};
static_assert(offsetof(SingleChunkMetadata, data) == 8, "data must be at offset 8");

struct ChunkMetadata {
    uint32_t magic;
    uint32_t num_deleted, num_created;
    AtomicPair first_chunk_data; // first = start_offset, second = num_pops
};

static_assert(offsetof(ChunkMetadata, first_chunk_data) == 16, "data must be at offset 16");