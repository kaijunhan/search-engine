#pragma once

#include "StringLib.h"
#include "crawler.h"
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

class AddrInfoWrapper {
  public:
    int status;
    addrinfo *head_addr;

    AddrInfoWrapper(const char *host, const char *port);

    ~AddrInfoWrapper();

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
};

struct HttpHeaderParser {
    bool valid;
    HttpResponseCode status_code;
    uint32_t content_length;

    Self::string_view
        transfer_encoding; // note: we do not support multiple encodings like gzip, chunked
    Self::string_view content_encoding;
    Self::string_view content_type;
    Self::string_view location;

    Self::string header;

    HttpHeaderParser(Self::string &&header)
        : valid(false), status_code(HttpResponseCode::NONE), content_length(0), transfer_encoding(),
          content_encoding(), content_type(), header(std::move(header)) {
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

    CrawlResult recvData();

  private:
    void socket_init();
    void socket_shutdown();

    int recv_wrapper(void *dest, size_t n);
    int send_wrapper(const void *dest, size_t n);

    /**
     * Reads header and maybe some parts of the body, returning the offset into buffer that counts
     * for the body if valid, -1 if invalid
     */
    int readHeaderOverflow(Self::string &buffer);
};
