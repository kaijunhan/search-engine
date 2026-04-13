#pragma once

#include "VectorLib.h"
#include <cstring>
#include <stdexcept>
#include <zlib.h>

class GzipSignal {
  public:
    GzipSignal() : zs(), out_buffer(), total_compressed(0), failed(false) {
        std::memset(&zs, 0, sizeof(zs));
        int ret = deflateInit2(&zs, Z_BEST_SPEED, Z_DEFLATED,
                               15 + 16, // gzip wrapper
                               8, Z_DEFAULT_STRATEGY);
        if (ret != Z_OK) {
            throw std::runtime_error("deflateInit2 failed");
        }
        out_buffer.resize(64 * 1024);
    }

    ~GzipSignal() { deflateEnd(&zs); }

    void reset() {
        deflateResetKeep(&zs);
        total_compressed = 0;
        failed = false;
    }

    bool feed(const char *data, size_t size) {
        if (failed) {
            return false;
        }
        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data));
        zs.avail_in = static_cast<uInt>(size);
        while (zs.avail_in > 0) {
            zs.next_out = reinterpret_cast<Bytef *>(out_buffer.data());
            zs.avail_out = static_cast<uInt>(out_buffer.size());
            int ret = deflate(&zs, Z_NO_FLUSH);
            if (ret != Z_OK) {
                failed = true;
                return false;
            }
            total_compressed += (out_buffer.size() - zs.avail_out);
        }
        return true;
    }

    size_t finish() {
        if (failed) {
            return 0;
        }
        zs.next_in = nullptr;
        zs.avail_in = 0;
        while (true) {
            zs.next_out = reinterpret_cast<Bytef *>(out_buffer.data());
            zs.avail_out = static_cast<uInt>(out_buffer.size());
            int ret = deflate(&zs, Z_FINISH);
            total_compressed += (out_buffer.size() - zs.avail_out);
            if (ret == Z_STREAM_END) {
                return total_compressed;
            }
            if (ret != Z_OK) {
                failed = true;
                return 0;
            }
        }
    }

    size_t compress_size(const char *data, size_t size) {
        reset();
        if (!feed(data, size)) {
            return 0;
        }
        return finish();
    }

  private:
    z_stream zs;
    Self::vector<char> out_buffer;
    size_t total_compressed;
    bool failed;
};