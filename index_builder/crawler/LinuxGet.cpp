#include "LinuxGet.h"
#include "VectorLib.h"
#include <cassert>
#include <errno.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <zlib.h>

constexpr uint32_t TIMEOUT_SEC = 1;
constexpr uint32_t TIMEOUT_USEC = 0;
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

Self::string buildGetHTTPReq(const char *host, const char *path) {
    size_t host_len = 0;
    while (host[host_len])
        ++host_len;
    size_t path_len = 0;
    while (path[path_len])
        ++path_len;
    const size_t estimated = 128 + host_len + path_len; // 128 for fixed parts

    Self::string req;
    req.reserve(estimated);
    req += "GET /";
    req += path;
    req += " HTTP/1.1\r\n";
    req += "Host: ";
    req += host;
    req += "\r\n";
    req += "User-Agent: LinuxGetUrl/2.0 closedaiengine@umich.edu (Linux)\r\n";
    req += "Accept: */*\r\n";
    req += "Accept-Encoding: identity\r\n";
    req += "Connection: close\r\n\r\n";
    return req;
}

ParsedUrl::ParsedUrl(const char *url) {
    // Assumes url points to static text but
    // does not check.

    CompleteUrl = url;

    pathBuffer = new char[strlen(url) + 1];
    const char *f;
    char *t;
    for (t = pathBuffer, f = url; *t++ = *f++;)
        ;

    Service = pathBuffer;

    const char Colon = ':', Slash = '/';
    char *p;
    for (p = pathBuffer; *p && *p != Colon; p++)
        ;

    if (*p) {
        // Mark the end of the Service.
        *p++ = 0;

        if (*p == Slash)
            p++;
        if (*p == Slash)
            p++;

        Host = p;

        for (; *p && *p != Slash && *p != Colon; p++)
            ;

        if (*p == Colon) {
            // Port specified.  Skip over the colon and
            // the port number.
            *p++ = 0;
            Port = +p;
            for (; *p && *p != Slash; p++)
                ;
        } else {
            Port = url[4] == 's' ? "443" : "80"; // default to port 443 for HTTPS
        }

        if (*p)
            // Mark the end of the Host and Port.
            *p++ = 0;

        // Whatever remains is the Path.
        Path = p;
    } else
        Host = Path = p;
}

ParsedUrl::~ParsedUrl() { delete[] pathBuffer; }

void SocketWrapper::socket_init() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        *failure_reason = "socket() call did not complete";
        throw std::runtime_error("socket() call did not complete...\n");
    }
    // set timeout on recv
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        *failure_reason = "setsockopt() call did not complete";
        throw std::runtime_error("setsockopt() call did not complete...\n");
    }
    if (is_ssl) {
        ssl_ctx = SSL_CTX_new(TLS_method());
        if (!ssl_ctx) {
            *failure_reason = "Creation of new SSL_CTX object failed";
            throw std::runtime_error("Creation of new SSL_CTX object failed...\n");
        }
        ssl = SSL_new(ssl_ctx);
        if (!ssl) {
            *failure_reason = "Creation of a new SSL structure failed";
            throw std::runtime_error("Creation of a new SSL structure failed...\n");
        }
        if (!SSL_set_fd(ssl, fd)) {
            *failure_reason = "file descriptor was not set as I/O facililty for TLS/SSL";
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
            SSL_CTX_free(ssl_ctx);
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
SocketWrapper::SocketWrapper(bool is_ssl_socket, Self::string *reason)
    : is_ssl(is_ssl_socket), failure_reason(reason) {
    socket_init();
}

SocketWrapper::~SocketWrapper() { socket_shutdown(); }

bool SocketWrapper::connectToAddrInfo(addrinfo *address, const char *hostname) {
    if (is_ssl) {
        SSL_set_tlsext_host_name(ssl, hostname);
    }

    for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next) {
        if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0) {
            try {
                if (!is_ssl || SSL_connect(ssl) > 0) {
                    return true;
                }
            } catch (std::runtime_error &e) {
                *failure_reason = "Error while trying to establish SSL connection";
                throw e;
            }
        }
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
            *failure_reason = "Error while trying to send HTTP request";
            return false;
        }
        total += sent;
    }
    return true;
}

int SocketWrapper::read_until_header_end(Self::string &buffer) {
    char buf;
    while (!(buffer.size() >= 4 &&
             (buffer[buffer.size() - 1] == '\n' && buffer[buffer.size() - 2] == '\r' &&
              buffer[buffer.size() - 3] == '\n' && buffer[buffer.size() - 4] == '\r'))) {
        if (recv_wrapper(&buf, 1) < 0) {
            *failure_reason = "Error while receiving bytes for the \"header\" OR \"chunked\" data";
            return -1;
        }
        buffer.pushBack(buf);
        if (buffer.size() >= MAX_BYTES_ALLOWED) {
            *failure_reason = "Content Length exceeds MAX_BYTES_ALLOWED";
            return -1;
        }
    }
    return 0;
}

void to_lower(Self::string &str) {
    for (char &c : str) {
        if (c >= 'A' && c <= 'Z') {
            c += 32;
        }
    }
}

Self::string get_header_value(const Self::string &response_header, Self::string &search_string) {
    size_t regular_index = response_header.find(search_string);
    to_lower(search_string);
    size_t lowercase_index = response_header.find(search_string);

    size_t header_index = std::min(regular_index, lowercase_index);

    if (header_index == Self::string::npos) {
        return Self::string{};
    }

    header_index += search_string.size();
    size_t end_index = response_header.find_first_of("\r\n", header_index);

    return response_header.substr(header_index, end_index - header_index);
}

Self::string gzip_decompress(Self::string &buff, Self::string *failure_reason) {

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
        *failure_reason = "Error while decompressing Gzip";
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
                *failure_reason = "Memory Error while decompressing Gzip";
                return "";
            }

            have = CHUNK - strm.avail_out;
            decompressed.append(reinterpret_cast<char *>(out.data()), have);

        } while (strm.avail_out == 0);
    } while (ret != Z_STREAM_END);

    inflateEnd(&strm);

    if (decompressed.size() >= MAX_BYTES_ALLOWED) {
        *failure_reason = "size of unzipped file exceed MAX_BYTES_ALLOWED";
        return "";
    }

    return decompressed;
}

Self::string SocketWrapper::recvData(Self::string &redirect_link) {
    Self::string response_header;
    Self::string content_buffer;

    char buf;
    if (read_until_header_end(response_header) < 0) {
        return "";
    }

    // If the response is not a 200 OK and not a redirect, then we cannot process

    if (response_header.find("200 OK") == Self::string::npos &&
        response_header.find("301 Moved Permanently") == Self::string::npos) {
        *failure_reason = "HTTP response was not \"OK\" or \"Moved Permanently\"";
        return "";
    }

    if (response_header.find("301 Moved Permanently") != Self::string::npos) {

        Self::string header = "Location: ";
        auto result = get_header_value(response_header, header);
        if (!result.empty()) {
            redirect_link = result;
        }

        return content_buffer;
    }
    // WE MUST HAVE A 200 OK RESPONSE SO WE RESET REDIRECT_LINK
    redirect_link = "";

    // Find Content-Length: xxxxx part of header
    Self::string con_length = "Content-Length: ";
    Self::string trans_encoding = "Transfer-Encoding: ";
    Self::string con_encoding = "Content-Encoding: ";
    Self::string con_type = "Content-Type: ";

    Self::string content_length_result = get_header_value(response_header, con_length);
    Self::string transfer_encoding_result = get_header_value(response_header, trans_encoding);
    Self::string content_encoding_result = get_header_value(response_header, con_encoding);
    Self::string content_type_result = get_header_value(response_header, con_type);

    // filter content by response type
    if (content_type_result.substr(0, 9) != "text/html") {
        *failure_reason = "Content-Type was not .HTML";
        return "";
    }

    if (!content_length_result.empty()) {

        uint32_t content_length = std::atoi(content_length_result.cstr());
        if (content_length >= MAX_BYTES_ALLOWED) {
            *failure_reason = "Content-Length exceeds MAX_BYTES_ALLOWED";
            return "";
        }
        content_buffer.resize(content_length);

        int bytes_recv = 0;
        int status = 0;

        do {
            status = recv_wrapper(content_buffer.data() + bytes_recv, content_length - bytes_recv);
            if (status < 0) {
                *failure_reason = "Error while parsing content body for standard transfer encoding";
                return "";
            }
            bytes_recv += status;
        } while (bytes_recv < content_length);

        if (!content_encoding_result.empty()) {

            Self::string encoding = content_encoding_result;
            if (encoding.find("gzip") != Self::string::npos) {
                return gzip_decompress(content_buffer, failure_reason);
            }
        }

    } else if (!transfer_encoding_result.empty()) {
        Self::string encoding_type = transfer_encoding_result;

        /*
        Each chunk is some data followed by \r\n
        The last chunk is just an empty chunk, which means, that when we encounter /r/n/r/n we know
        to stop reading Do we even need to strip \r\n ???
        */
        if (encoding_type.find("chunked") != Self::string::npos) {
            if (read_until_header_end(content_buffer) < 0) {
                return "";
            }
        } else if (encoding_type.find("gzip") != Self::string::npos) {
            return gzip_decompress(content_buffer, failure_reason);
        }
    }
    return content_buffer;
}
