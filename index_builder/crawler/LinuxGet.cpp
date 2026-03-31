#include "LinuxGet.h"
#include "VectorLib.h"
#include "crawler.h"
#include "spdlog/spdlog.h"
#include <cassert>
#include <errno.h>
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdexcept>
#include <sys/poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <zlib.h>

constexpr uint32_t TIMEOUT_SEC = 1;
constexpr uint32_t TIMEOUT_USEC = 500000; // 0.5 seconds
constexpr uint32_t MAX_BYTES_ALLOWED = 5000000;

timeval timeout = {.tv_sec = TIMEOUT_SEC, .tv_usec = TIMEOUT_USEC};

AddrInfoWrapper::AddrInfoWrapper(const char *host, const char *port) {
    memset(&hints, 0, sizeof(addrinfo));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    // after sucess address points to a linked list of addrinfo structures. each of which
    // specifies a socket address and information for use in creating a socket with which to use
    // that socket address.
    status = getaddrinfo(host, port, &hints, &head_addr);
}

AddrInfoWrapper::~AddrInfoWrapper() {
    if (status == 0) {
        freeaddrinfo(head_addr);
    }
}

Self::string buildGetHTTPReq(const ParsedUrl &parsed_url) {
    static constexpr auto base_header_size = 148; // 147 if no ?, 148 if include ?
    Self::string req;
    req.reserve(base_header_size + parsed_url.host.size() + parsed_url.path.size() +
                parsed_url.queries.size());

    req += "GET /";
    if (!parsed_url.path.empty()) {
        req += parsed_url.path;
    }
    if (!parsed_url.queries.empty()) {
        req += "?";
        req += parsed_url.queries;
    }
    req += " HTTP/1.1\r\n";
    req += "Host: ";
    req += parsed_url.host;
    req += "\r\n";
    req += "User-Agent: LinuxGetUrl/2.0 closedaiengine@umich.edu (Linux)\r\n";
    req += "Accept: */*\r\n";
    req += "Accept-Encoding: identity\r\n";
    req += "Connection: close\r\n\r\n";
    return req;
}

void SocketWrapper::socket_init() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        throw std::runtime_error("socket() call did not complete...\n");
    }
    // set timeout on recv
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        throw std::runtime_error("setsockopt() call did not complete...\n");
    }
    if (is_ssl) {
        struct SSLCtxDeleter {
            void operator()(SSL_CTX *ctx) const { SSL_CTX_free(ctx); }
        };
        // we make this once per thread, using unique ptr so it cleans up itself
        // this context can be reused across connections
        // perf reports showed creating and deleting is quite expensive
        static thread_local Self::UniquePtr<SSL_CTX, SSLCtxDeleter> ctx(SSL_CTX_new(TLS_method()));
        if (!ctx) {
            throw std::runtime_error("Creation of new SSL_CTX object failed");
        }
        ssl = SSL_new(ctx.get());
        if (!ssl) {
            throw std::runtime_error("Creation of a new SSL structure failed...\n");
        }
        if (!SSL_set_fd(ssl, fd)) {
            throw std::runtime_error(
                "file descriptor was not set as I/O facililty for TLS/SSL...\n");
        }
    }
}

void SocketWrapper::socket_shutdown() {
    if (fd != -1) {
        if (is_ssl) {
            SSL_shutdown(ssl);
            SSL_free(ssl);
        }
        close(fd);
    }
}

int SocketWrapper::recv_wrapper(void *dest, size_t n) {
    if (is_ssl) {
        return SSL_read(ssl, dest, n);
    } else {
        return recv(fd, dest, n, 0);
    }
}

int SocketWrapper::send_wrapper(const void *dest, size_t n) {
    if (is_ssl) {
        return SSL_write(ssl, dest, n);
    } else {
        return send(fd, dest, n, 0);
    }
}

// FIXME: Got rid of initializer list, could this lead to performance overhead?
// This just looks way cleaner if we use the functions that we have already defined.
SocketWrapper::SocketWrapper(bool is_ssl_socket) : is_ssl(is_ssl_socket) { socket_init(); }

SocketWrapper::~SocketWrapper() { socket_shutdown(); }

bool SocketWrapper::connectToAddrInfo(addrinfo *address, const char *hostname) {
    if (is_ssl) {
        SSL_set_tlsext_host_name(ssl, hostname);
    }

    for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next) {
        int flags = fcntl(fd, F_GETFL, 0);

        // set non-blocking for connect, and restore after
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);

        int ret = connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen);
        if (ret < 0 && errno != EINPROGRESS) {
            SPDLOG_WARN("[SocketWrapper] connect failed for {}: {}", hostname, strerror(errno));
            fcntl(fd, F_SETFL, flags);
            continue;
        }

        if (ret != 0) {
            struct pollfd pfd{fd, POLLOUT, 0};
            if (poll(&pfd, 1, 3000) <= 0 || !(pfd.revents & POLLOUT)) {
                SPDLOG_WARN("[SocketWrapper] connect timed out to {}", hostname);
                fcntl(fd, F_SETFL, flags);
                continue;
            }
            int err = 0;
            socklen_t errlen = sizeof(err);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
            if (err != 0) {
                SPDLOG_WARN("[SocketWrapper] connect failed for {}: {}", hostname, strerror(err));
                fcntl(fd, F_SETFL, flags);
                continue;
            }
        }
        fcntl(fd, F_SETFL, flags);

        if (!is_ssl) {
            return true;
        }
        int ssl_ret = SSL_connect(ssl);
        if (ssl_ret > 0) {
            return true;
        }
        char err_buf[256];
        ERR_error_string_n(ERR_get_error(), err_buf, sizeof(err_buf));
        SPDLOG_WARN("[SocketWrapper] SSL handshake failed for {}: {}", hostname, err_buf);
    }
    return false;
}

bool SocketWrapper::sendData(const Self::string &data) {
    size_t total = 0;
    const auto len = data.size();
    while (total < len) {
        auto sent = send_wrapper(data.data() + total, data.size() - total);
        if (sent == -1) {
            if (errno == EINTR)
                continue;
            SPDLOG_WARN("[SocketWrapper] send failed: {}", strerror(errno));
            return false;
        }
        total += sent;
    }
    return true;
}

int SocketWrapper::readHeaderOverflow(Self::string &buffer) {
    char buf[512];
    int index = 0;
    while (true) {
        // recv in chunks -> faster
        int n = recv_wrapper(buf, sizeof(buf));
        if (n <= 0) {
            SPDLOG_WARN("[SocketWrapper] error while receiving header/chunked data: {}",
                        strerror(errno));
            return -1;
        }
        buffer.append(buf, n); // unfortunately we have to search buffer and not buf since header
                               // can be read in different chunks
        if (buffer.size() > MAX_BYTES_ALLOWED) [[unlikely]] {
            SPDLOG_WARN("[SocketWrapper] content length exceeds MAX_BYTES_ALLOWED");
            return -1;
        }
        // header can appear anywhere from [size - (n+3), size)
        char expected = '\r';
        int consecutive = 0;
        size_t curr = buffer.size() > (n + 3) ? buffer.size() - (n + 3) : 0;
        for (; curr < buffer.size(); ++curr) {
            if (buffer[curr] == expected) {
                ++consecutive;
                expected = expected == '\r' ? '\n' : '\r';
                if (consecutive == 4) {
                    return static_cast<int>(curr + 1);
                }
            } else {
                consecutive = 0;
                expected = '\r';
            }
        }
    }
    return -1;
}

Self::string gzip_decompress(Self::string &buff) {

    int ret;
    unsigned have;
    z_stream strm = {};
    const size_t CHUNK = 16384;

    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;
    strm.avail_in = 0;
    strm.next_in = Z_NULL;

    ret = inflateInit2(&strm, 16 + MAX_WBITS); // 16 + MAX_WBITS for gzip
    if (ret != Z_OK) {
        SPDLOG_WARN("[gzip] error while decompressing gzip");
        return "";
    }

    size_t bytes_remaining = buff.size();
    const char *current_pos = buff.data();
    Self::vector<unsigned char> out(CHUNK);
    Self::string decompressed;

    do { // decompress until deflate stream ends or eof
        size_t chunk_size = std::min(bytes_remaining, (size_t)CHUNK);
        if (chunk_size == 0) {
            break;
        }

        strm.avail_in = chunk_size;
        strm.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(current_pos));
        current_pos += chunk_size;
        bytes_remaining -= chunk_size;

        do { // run inflate until output buffer not full
            strm.avail_out = CHUNK;
            strm.next_out = out.data(); // bc out is a vector

            ret = inflate(&strm, Z_NO_FLUSH);
            assert(ret != Z_STREAM_ERROR); // state not clobbered no idea what that means

            switch (ret) {
            case Z_NEED_DICT:
                ret = Z_DATA_ERROR;
            case Z_DATA_ERROR:
            case Z_MEM_ERROR:
                inflateEnd(&strm);
                SPDLOG_WARN("[gzip] memory error while decompressing gzip");
                return "";
            }

            have = CHUNK - strm.avail_out;
            decompressed.append(reinterpret_cast<char *>(out.data()), have);

        } while (strm.avail_out == 0);
    } while (ret != Z_STREAM_END);

    inflateEnd(&strm);

    if (decompressed.size() >= MAX_BYTES_ALLOWED) {
        SPDLOG_WARN("[gzip] size of unzipped file exceeds MAX_BYTES_ALLOWED");
        return "";
    }

    return decompressed;
}

Self::string HttpResponseCodeString(HttpResponseCode code) {
    switch (code) {
        case HttpResponseCode::NONE: return "Unknown";
        case HttpResponseCode::OK: return "200";
        case HttpResponseCode::MOVED_PERMANENTLY: return "301";
        case HttpResponseCode::MOVED_TEMPORARILY: return "302";
        case HttpResponseCode::SEE_OTHER: return "303";
        case HttpResponseCode::TEMPORARY_REDIRECT: return "307";
        default: return "Unknown";
    }
}

CrawlResult SocketWrapper::recvData() {
    static constexpr auto avg_header_len = 1024;
    Self::string response_header;
    Self::string content_buffer;

    response_header.reserve(avg_header_len);

    int body_offset = readHeaderOverflow(response_header);
    if (body_offset < 0) {
        return {CrawlResult::Type::Error, Self::string("error receiving header")};
    }
    assert(response_header.size() - body_offset < 512); // readHeaderOverflow
    // move the overflow body data if present
    // reserve more space than needed since we are gonna push in later anyways
    content_buffer.reserve(response_header.size());
    content_buffer.append(response_header.data() + body_offset,
                          response_header.size() - body_offset);
    response_header.resize(body_offset);
    HttpHeaderParser parsed_header(std::move(response_header));
    if (!parsed_header.valid) {
        return {CrawlResult::Type::Error, Self::string("could not parse HTTP response header")};
    }

    switch (parsed_header.status_code) {
        case HttpResponseCode::NONE:
            return {CrawlResult::Type::Error, Self::string("could not parse HTTP status code")};
        case HttpResponseCode::MOVED_PERMANENTLY:
        case HttpResponseCode::MOVED_TEMPORARILY:
        case HttpResponseCode::TEMPORARY_REDIRECT:
        case HttpResponseCode::SEE_OTHER:
            if (!parsed_header.location.empty()) {
                return {CrawlResult::Type::Redirect, Self::string(parsed_header.location)};
            }
            return {CrawlResult::Type::Error,
                HttpResponseCodeString(parsed_header.status_code) + " received but no Location header found"};
        case HttpResponseCode::OK:
            break;
    }

    // We have 200 OK at this point

    // filter content by response type
    if (!parsed_header.content_type.startsWith("text/html")) {
        return {CrawlResult::Type::Error, Self::string("content-type was not text/html")};
    }

    // special receiving for chunked/gzip encoding, takes priority over content-length
    if (!parsed_header.transfer_encoding.empty()) {
        if (parsed_header.transfer_encoding == "chunked") {
            // read everything first
            char buf[4096];
            while (true) {
                int n = recv_wrapper(buf, sizeof(buf));
                if (n <= 0) {
                    break;
                }
                content_buffer.append(buf, n);
                if (content_buffer.size() > MAX_BYTES_ALLOWED) {
                    return {CrawlResult::Type::Error,
                            Self::string("content length exceeds MAX_BYTES_ALLOWED")};
                }
                size_t size = content_buffer.size(); // we don't expect more data past 0\r\n\r\n so
                                                     // we can safely check last few bytes
                if (size >= 5 && content_buffer[size - 5] == '0' &&
                    content_buffer[size - 4] == '\r' && content_buffer[size - 3] == '\n' &&
                    content_buffer[size - 2] == '\r' && content_buffer[size - 1] == '\n') {
                    break;
                }
            }
            // decode the data before returning it (we decode in place)
            size_t i = 0, write_index = 0;
            size_t chunk_size;
            for (; i < content_buffer.size();) {
                chunk_size = 0; // first decode the hex bytes
                // https://httpwg.org/specs/rfc9112.html#chunked.extension : need to account for
                // weird ';' ext
                for (; i < content_buffer.size() && content_buffer[i] != '\r' &&
                       content_buffer[i] != ';';
                     ++i) {
                    char c = content_buffer[i];
                    if (c >= '0' && c <= '9') {
                        chunk_size = chunk_size * 16 + (c - '0');
                    } else if (c >= 'a' && c <= 'f') {
                        chunk_size = chunk_size * 16 + (c - 'a' + 10);
                    } else if (c >= 'A' && c <= 'F') {
                        chunk_size = chunk_size * 16 + (c - 'A' + 10);
                    }
                }

                if (chunk_size == 0) {
                    break; // final chunk size is 0
                }

                // adv to data bytes
                for (; i < content_buffer.size() && content_buffer[i] != '\n'; ++i) {
                };
                ++i; // skip '\n'

                if (i + chunk_size > content_buffer.size()) {
                    return {CrawlResult::Type::Error,
                            Self::string("chunked encoding: missing chunk data")};
                }
                // move chunk_size amount of data to the right place
                memmove(content_buffer.data() + write_index, content_buffer.data() + i, chunk_size);
                write_index += chunk_size;
                i += chunk_size + 2; // skip data + \r\n
            }
            content_buffer.resize(write_index);
            if (parsed_header.content_encoding == "gzip") {
                auto decompressed = gzip_decompress(content_buffer);
                if (!decompressed.empty()) {
                    return {CrawlResult::Type::Content, std::move(decompressed)};
                }
                return {CrawlResult::Type::Error, Self::string("gzip decompression failed")};
            }
            return {CrawlResult::Type::Content, std::move(content_buffer)};

        } else if (parsed_header.transfer_encoding == "gzip") {
            // Rare case here: no content-length, no idea when the data ends -> we keep reading
            // until connection close or we exceed the MAX_BYTES
            SPDLOG_WARN("[crawler] Transfer-Encoding: gzip encountered — rare path");
            char buf[4096];
            int n;
            while ((n = recv_wrapper(buf, sizeof(buf))) > 0) {
                content_buffer.append(buf, n);
                if (content_buffer.size() > MAX_BYTES_ALLOWED) {
                    return {CrawlResult::Type::Error,
                            Self::string("content length exceeds MAX_BYTES_ALLOWED")};
                }
            }
            auto decoded = gzip_decompress(content_buffer);
            if (!decoded.empty()) {
                return {CrawlResult::Type::Content, std::move(decoded)};
            }
            return {CrawlResult::Type::Error, Self::string("gzip decompression failed")};
        }
        // unsupported encoding
        return {CrawlResult::Type::Error, Self::string("unsupported transfer encoding")};
    }

    // regular receiving with content-length specified
    if (parsed_header.content_length > 0) {
        auto content_length = parsed_header.content_length;
        if (content_length >= MAX_BYTES_ALLOWED) {
            return {CrawlResult::Type::Error,
                    Self::string("content-length exceeds MAX_BYTES_ALLOWED")};
        }
        int bytes_recv = content_buffer.size(); // overflowed bytes from header
        content_buffer.resize(content_length);
        if (bytes_recv > content_length) {
            return {CrawlResult::Type::Content, std::move(content_buffer)};
        }

        int status = 0;
        do {
            status = recv_wrapper(content_buffer.data() + bytes_recv, content_length - bytes_recv);
            if (status <= 0) {
                return {CrawlResult::Type::Error, Self::string("error while parsing content body")};
            }
            bytes_recv += status;
        } while (bytes_recv < content_length);

        if (parsed_header.content_encoding == "gzip") {
            auto res = gzip_decompress(content_buffer);
            if (!res.empty()) {
                return {CrawlResult::Type::Content, std::move(res)};
            }
            return {CrawlResult::Type::Error, Self::string("gzip decompression failed")};
        }
        return {CrawlResult::Type::Content, std::move(content_buffer)};
    }
    // If the server doesn't specify content-length nor encoding, it probably wasn't that good a
    // server anyway -> can ignore
    return {CrawlResult::Type::Error, Self::string("no Content-Length or Transfer-Encoding")};
}

bool HttpHeaderParser::parse() {
    size_t i = 0;
    const size_t len = header.size();

    // parse status line: "HTTP/1.1 XXX ..."
    if (!(len >= 8 && header[0] == 'H' && header[1] == 'T' && header[2] == 'T' &&
          header[3] == 'P' && header[4] == '/' && header[5] == '1' && header[6] == '.')) {
        // we only support HTTP/1.X for now
        return false;
    }
    i += 9; // skip "HTTP/1.X "

    if (i + 3 <= len) {
        if (header[i] == '2' && header[i + 1] == '0' && header[i + 2] == '0') {
            status_code = HttpResponseCode::OK;
        } else if (header[i] == '3' && header[i + 1] == '0' && header[i + 2] == '1') {
            status_code = HttpResponseCode::MOVED_PERMANENTLY;
        }
    } else {
        return false;
    }
    i = i + 3;

    for (; i < len && header[i] != '\n'; ++i) {
    };
    ++i; // skip '\n'

    // parse header fields line by line
    while (i < len) {
        size_t line_start = i;
        size_t colon = line_start;

        // find end of data in a line '\r'
        for (; i < len && header[i] != '\r'; ++i) {
            if (colon == line_start && header[i] == ':') {
                colon = i;
            }
        };

        if (i == line_start) {
            // "\r\n\r\n"
            //       ^ line_start must be here in this case
            break;
        }

        if (colon == line_start) {
            if (i + 2 < len) {
                i += 2;
            }
            continue; // skip this line since no : found
        }

        Self::string key_lower(header.data() + line_start, colon - line_start);
        to_lower(key_lower);
        size_t value_index = colon + 1;
        // skip leading spaces
        for (; value_index < i && header[value_index] == ' '; ++value_index) {
        }

        Self::string_view value(header.data() + value_index, i - value_index);

        if (i + 2 < len) {
            // skip "\r\n" so next line_start is correct
            i += 2;
        }

        if (key_lower == "content-length") {
            content_length = (uint32_t)std::atoi(value.data());
        } else if (key_lower == "transfer-encoding") {
            transfer_encoding = value;
        } else if (key_lower == "content-encoding") {
            content_encoding = value;
        } else if (key_lower == "content-type") {
            content_type = value;
        } else if (key_lower == "location") {
            location = value;
        }
    }
    return true;
}