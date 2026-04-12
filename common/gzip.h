#pragma once

#include "VectorLib.h"
#include <cstring>
#include <stdexcept>
#include <zlib.h>

#include <stdexcept>
#include <zlib.h>

class GzipSignal {
  public:
    GzipSignal() {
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

    size_t compress_size(const char *data, size_t size) {
        deflateResetKeep(&zs);

        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data));
        zs.avail_in = static_cast<uInt>(size);

        zs.next_out = reinterpret_cast<Bytef *>(out_buffer.data());
        zs.avail_out = static_cast<uInt>(out_buffer.size());

        size_t last_total = 0;

        while (true) {
            int ret = deflate(&zs, Z_FINISH);

            if (ret == Z_STREAM_END) {
                return zs.total_out;
            }

            if (ret != Z_OK) {
                return 0;
            }

            last_total = zs.total_out;

            zs.next_out = reinterpret_cast<Bytef *>(out_buffer.data());
            zs.avail_out = static_cast<uInt>(out_buffer.size());
        }

        return last_total;
    }

  private:
    z_stream zs;
    Self::vector<char> out_buffer;
};
