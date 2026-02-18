#pragma once

#include <cstring>
#include <netdb.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>
#include <openssl/ssl.h>

#include <iostream>

std::string buildGetHTTPReq(const char *host, const char *path);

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

class SocketWrapper
{

private:
    

    void socket_init();
    void socket_shutdown();

    int recv_wrapper(void* dest, size_t n);
    int send_wrapper(const void* dest, size_t n);

    void read_until_header_end(std::string &buffer);

public:

    int fd;
    bool is_ssl;
    SSL_CTX *ssl_ctx;
    SSL *ssl;

    SocketWrapper(bool is_ssl_socket);
    ~SocketWrapper();

    bool connectToAddrInfo(addrinfo *address, const char* hostname);

    bool sendData(const std::string &data);

    std::string recvData(std::string &redirect_link);
};
