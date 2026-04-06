#pragma once

#include "StringLib.h"
#include "types.h"
#include <cstring>
#include <netdb.h>
#include <openssl/ssl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

inline void to_lower(Self::string &str) {
    for (char &c : str) {
        if (c >= 'A' && c <= 'Z') {
            c += 32;
        }
    }
}

Self::string buildGetHTTPReq(const ParsedUrl &parsed_url);
Self::string buildGetRobotsHTTPReq(const ParsedUrl &parsed_url);

class AddrInfoWrapper {
  public:
    int status;
    addrinfo *head_addr;

    AddrInfoWrapper(const char *host, const char *port);

    ~AddrInfoWrapper();

    AddrInfoWrapper(AddrInfoWrapper &&other) noexcept
        : status(other.status), head_addr(other.head_addr) {
        other.status = -1;
        other.head_addr = nullptr;
    }

  private:
    addrinfo hints;
};

enum class HttpResponseCode : uint16_t {
    NONE = 0,
    OK = 200,
    MOVED_PERMANENTLY = 301,
    MOVED_TEMPORARILY = 302,
    SEE_OTHER = 303,
    TEMPORARY_REDIRECT = 307,
    NOT_FOUND = 404,
    GONE = 410,
    TOO_MANY_REQUESTS = 429,
};

enum class ContentType {
    Unknown,
    HTML,
    XML,
};

struct HttpHeaderParser {
    bool valid;
    bool connection_close;
    ContentType content_type;
    HttpResponseCode status_code;
    uint32_t content_length;

    Self::string_view
        transfer_encoding; // note: we do not support multiple encodings like gzip, chunked
    Self::string_view content_encoding;

    Self::string_view location;

    Self::string header;

    HttpHeaderParser(Self::string &&header)
        : valid(false), connection_close(false), status_code(HttpResponseCode::NONE),
          content_length(0), transfer_encoding(), content_encoding(),
          content_type(ContentType::Unknown), header(std::move(header)) {
        to_lower(
            header); // lowercase everything once TODO: might be better to do it on the fly though

        valid = parse();
    };

  private:
    bool parse();
};

class SocketWrapper {
  public:
    int fd;
    bool is_ssl;
    SSL *ssl;

    SocketWrapper(bool is_ssl_socket);
    ~SocketWrapper();

    bool connectToAddrInfo(addrinfo *address, const char *hostname);

    bool sendData(const Self::string &data);

    SocketWrapper(SocketWrapper &) = delete;
    SocketWrapper &operator=(SocketWrapper &) = delete;

    SocketWrapper(SocketWrapper &&other) noexcept
        : fd(other.fd), is_ssl(other.is_ssl), ssl(other.ssl) {
        other.fd = -1;
        other.ssl = nullptr;
    }
    SocketWrapper &operator=(SocketWrapper &&other) {
        if (this == &other) {
            return *this;
        }
        socket_shutdown();
        fd = other.fd;
        is_ssl = other.is_ssl;
        ssl = other.ssl;

        other.fd = -1;
        other.ssl = nullptr;

        return *this;
    }

    /**
     * Reads header and maybe some parts of the body, returning the offset into buffer that counts
     * for the body if valid, -1 if invalid
     */
    int readHeaderOverflow(Self::string &buffer);
    void socket_init();
    void socket_shutdown();
    int recv_wrapper(void *dest, size_t n);
    int send_wrapper(const void *dest, size_t n);
};

Self::string gzip_decompress(Self::string &buff);
bool chunkedDecode(Self::string &content_buffer);