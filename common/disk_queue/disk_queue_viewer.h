/**
Class to view disk queue contents. Is read-only. Does not have any guarantees on the contents if a
DiskQueue is running on the file. It also operates on a per-file basis and not per-queue.
*/
#pragma once

#include "../string_lib/StringLib.h"
#include "disk_type.h"
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

template <typename T, typename SizeType>
    requires DiskReadableData<T, SizeType>
class DiskQueueViewer {
  public:
    DiskQueueViewer(const Self::string &chunk_path)
        : fd(-1), data(nullptr), filesize(0), curr_offset(0), end_offset(0) {
        fd = open(chunk_path.cstr(), O_RDONLY);
        if (fd == -1) {
            throw std::runtime_error(("Failed to open chunk: " + chunk_path).cstr());
        }

        struct stat st;
        if (fstat(fd, &st) == -1) {
            throw std::runtime_error("Failed to stat chunk file");
        }
        filesize = st.st_size;

        data = static_cast<const char *>(mmap(nullptr, filesize, PROT_READ, MAP_SHARED, fd, 0));
        if (data == MAP_FAILED) {
            throw std::runtime_error(("Failed to mmap chunk file: " + chunk_path).cstr());
        }

        curr_offset = sizeof(SingleChunkMetadata);

        const auto *header = reinterpret_cast<const SingleChunkMetadata *>(data);
        end_offset = header->data.first();
        _size = header->data.second();
    }

    ~DiskQueueViewer() {
        if (data != MAP_FAILED && data != nullptr) {
            {
                munmap(const_cast<char *>(data), filesize);
            }
        }
        if (fd != -1) {
            close(fd);
        }
    }

    // non-copyable
    DiskQueueViewer(const DiskQueueViewer &) = delete;
    DiskQueueViewer &operator=(const DiskQueueViewer &) = delete;

    std::optional<T> getNext() {
        if (curr_offset + sizeof(SizeType) >= end_offset) {
            return std::nullopt;
        }

        SizeType entry_size;
        memcpy(&entry_size, data + curr_offset, sizeof(SizeType));

        const char *start = data + curr_offset + sizeof(SizeType);
        const char *end = start + entry_size;
        if (end > data + end_offset) {
            return std::nullopt;
        }

        T result = T::read(start, start + entry_size);
        curr_offset += sizeof(SizeType) + entry_size;

        return result;
    }

    bool adv(uint32_t i) {
        while (curr_offset < end_offset) {
            if (i == 0) {
                return true;
            }
            const char *start = data + curr_offset;
            SizeType entry_size;
            memcpy(&entry_size, start, sizeof(SizeType));
            curr_offset += sizeof(SizeType) + entry_size;
            --i;
        }
        return false;
    }

    size_t size() { return _size; }

    bool done() const { return curr_offset >= end_offset; }

  private:
    int fd;
    const char *data;
    size_t _size;
    size_t filesize;
    size_t curr_offset;
    size_t end_offset;
};