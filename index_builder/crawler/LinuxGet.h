#pragma once

#include "StringLib.h"
#include <cstring>
#include <netdb.h>
#include <openssl/ssl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/time.h>


constexpr uint32_t TIMEOUT_SEC = 0;
constexpr uint32_t TIMEOUT_USEC = 5e+6;

timeval timeout = {
  TIMEOUT_SEC,
  TIMEOUT_USEC
};


Self::string buildGetHTTPReq(const char *host, const char *path);

class ParsedUrl {
  public:
    const char *CompleteUrl;
    const char *Service, *Host, *Port, *Path;

    ParsedUrl(const char *url);

    ~ParsedUrl();

  private:
    char *pathBuffer;
};

class AddrInfoWrapper {
  public:
    int status;
    addrinfo *head_addr;

    AddrInfoWrapper(const char *host, const char *port);

    ~AddrInfoWrapper();

  private:
    addrinfo hints;
};

class SocketWrapper {

  private:
    void socket_init();
    void socket_shutdown();

    int recv_wrapper(void *dest, size_t n);
    int send_wrapper(const void *dest, size_t n);

    int read_until_header_end(Self::string &buffer);

  public:
    int fd;
    bool is_ssl;
    SSL_CTX *ssl_ctx;
    SSL *ssl;

    SocketWrapper(bool is_ssl_socket);
    ~SocketWrapper();

    bool connectToAddrInfo(addrinfo *address, const char *hostname);

    bool sendData(const Self::string &data);

    Self::string recvData(Self::string &redirect_link);
};
