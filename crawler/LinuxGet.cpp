#include "LinuxGet.h"
#include "VectorLib.h"
#include "spdlog/spdlog.h"
#include <cassert>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdexcept>
#include <string>
#include <sys/poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <zlib.h>

constexpr uint32_t TIMEOUT_SEC = 1;
constexpr uint32_t TIMEOUT_USEC = 500000; // 0.5 seconds
constexpr uint32_t MAX_BYTES_ALLOWED = 5000000;

timeval timeout = {.tv_sec = TIMEOUT_SEC, .tv_usec = TIMEOUT_USEC};

AddrInfoWrapper::AddrInfoWrapper(const char *host, const char *port) : hints() {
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
    req += "Connection: keep-alive\r\n\r\n";
    return req;
}

Self::string buildGetRobotsHTTPReq(const ParsedUrl &parsed_url) {
    static constexpr auto base_header_size = 15 + 11 + 6 + 2 + 62 + 13 + 27 + 26;
    Self::string req;
    req.reserve(base_header_size + parsed_url.host.size());

    req += "GET /robots.txt";
    req += " HTTP/1.1\r\n";
    req += "Host: ";
    req += parsed_url.host;
    req += "\r\n";
    req += "User-Agent: LinuxGetUrl/2.0 closedaiengine@umich.edu (Linux)\r\n";
    req += "Accept: */*\r\n";
    req += "Accept-Encoding: identity\r\n";
    req += "Connection: keep-alive\r\n\r\n";
    return req;
}

void SocketWrapper::socket_init() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        throw std::runtime_error("socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) failed: " +
                                 std::string(strerror(errno)));
    }
    // set timeout on recv
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        throw std::runtime_error("setsockopt(SO_RCVTIMEO) failed: " + std::string(strerror(errno)));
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
            const unsigned long ssl_err = ERR_get_error();
            if (ssl_err != 0) {
                char err_buf[256] = {0};
                ERR_error_string_n(ssl_err, err_buf, sizeof(err_buf));
                throw std::runtime_error("SSL_CTX_new(TLS_method()) failed: " +
                                         std::string(err_buf));
            }
            throw std::runtime_error("SSL_CTX_new(TLS_method()) failed: " +
                                     std::string(strerror(errno)));
        }
        ssl = SSL_new(ctx.get());
        if (!ssl) {
            const unsigned long ssl_err = ERR_get_error();
            if (ssl_err != 0) {
                char err_buf[256] = {0};
                ERR_error_string_n(ssl_err, err_buf, sizeof(err_buf));
                throw std::runtime_error("SSL_new failed: " + std::string(err_buf));
            }
            throw std::runtime_error("SSL_new failed: " + std::string(strerror(errno)));
        }
        if (!SSL_set_fd(ssl, fd)) {
            const unsigned long ssl_err = ERR_get_error();
            if (ssl_err != 0) {
                char err_buf[256] = {0};
                ERR_error_string_n(ssl_err, err_buf, sizeof(err_buf));
                throw std::runtime_error("SSL_set_fd failed: " + std::string(err_buf));
            }
            throw std::runtime_error("SSL_set_fd failed: " + std::string(strerror(errno)));
        }
    }
}

void SocketWrapper::socket_shutdown() {
    if (fd != -1) {
        if (is_ssl && ssl) {
            SSL_shutdown(ssl);
            SSL_free(ssl);
        }
        close(fd);
        fd = -1;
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
            if (decompressed.size() >= MAX_BYTES_ALLOWED) {
                SPDLOG_WARN("[gzip] size of unzipped file exceeds MAX_BYTES_ALLOWED");
                return "";
            }

        } while (strm.avail_out == 0);
    } while (ret != Z_STREAM_END);

    inflateEnd(&strm);

    return decompressed;
}
bool chunkedDecode(Self::string &content_buffer) {
    size_t i = 0, write_index = 0;
    size_t chunk_size;
    for (; i < content_buffer.size();) {
        chunk_size = 0; // first decode the hex bytes
        // https://httpwg.org/specs/rfc9112.html#chunked.extension : need to account for
        // weird ';' ext
        for (; i < content_buffer.size() && content_buffer[i] != '\r' && content_buffer[i] != ';';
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
            return false;
        }
        // move chunk_size amount of data to the right place
        memmove(content_buffer.data() + write_index, content_buffer.data() + i, chunk_size);
        write_index += chunk_size;
        i += chunk_size + 2; // skip data + \r\n
    }
    content_buffer.resize(write_index);
    return true;
}

Self::string HttpResponseCodeString(HttpResponseCode code) {
    switch (code) {
    case HttpResponseCode::NONE:
        return "Unknown";
    case HttpResponseCode::OK:
        return "200";
    case HttpResponseCode::MOVED_PERMANENTLY:
        return "301";
    case HttpResponseCode::MOVED_TEMPORARILY:
        return "302";
    case HttpResponseCode::SEE_OTHER:
        return "303";
    case HttpResponseCode::TEMPORARY_REDIRECT:
        return "307";
    case HttpResponseCode::TOO_MANY_REQUESTS:
        return "429";
    default:
        return "Unknown";
    }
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
        } else if (header[i] == '3' && header[i + 1] == '0') {
            switch (header[i + 2]) {
            case '1':
                status_code = HttpResponseCode::MOVED_PERMANENTLY;
                break;
            case '2':
                status_code = HttpResponseCode::MOVED_TEMPORARILY;
                break;
            case '3':
                status_code = HttpResponseCode::SEE_OTHER;
                break;
            case '7':
                status_code = HttpResponseCode::TEMPORARY_REDIRECT;
                break;
            default:
                return false;
            }
        } else if (header[i] == '4') {
            if (header[i + 1] == '2' && header[i + 2] == '9') {
                status_code = HttpResponseCode::TOO_MANY_REQUESTS;
            } else if (header[i + 1] == '0' && header[i + 2] == '4') {
                status_code = HttpResponseCode::NOT_FOUND;
            } else if (header[i + 1] == '1' && header[i + 2] == '0') {
                status_code = HttpResponseCode::GONE;
            }
        }

        else {
            return false;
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
            uint32_t result = 0;
            for (size_t j = 0; j < value.size() && value[j] >= '0' && value[j] <= '9'; ++j) {
                result = result * 10 + (value[j] - '0');
            }
            content_length = result;
        } else if (key_lower == "transfer-encoding") {
            transfer_encoding = value;
        } else if (key_lower == "content-encoding") {
            content_encoding = value;
        } else if (key_lower == "content-type") {
            // NOTE: not the best way of parsing, ideally one check and done
            if (value.startsWith("text/html")) {
                content_type = ContentType::HTML;
            } else if (value.startsWith("application/xhtml+xml") || value.startsWith("text/xml") ||
                       value.startsWith("application/xml")) {
                content_type = ContentType::XML;
            }
        } else if (key_lower == "location") {
            location = value;
        } else if (key_lower == "connection") {
            if (value.startsWith("close")) {
                connection_close = true;
            }
        }
    }
    return true;
}