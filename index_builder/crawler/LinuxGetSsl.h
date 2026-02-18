#pragma once

#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <sstream>

#include <iostream>
#include "LinuxGetUrl.h"


class ParsedUrlSSL
{
public:
    const char *CompleteUrl;
    const char *Service, *Host, *Port, *Path;

    ParsedUrlSSL(const char *url);

    ~ParsedUrlSSL();

private:
    char *pathBuffer;
};

class SSLTCPv4Socket
{

private:
    void socket_init();
    void socket_shutdown();
    void read_until_header_end(std::string &buffer);

public:
    int fd;
    SSL_CTX *ssl_ctx;
    SSL *ssl;
    SSLTCPv4Socket();
    ~SSLTCPv4Socket();

    bool connectToAddrInfo(addrinfo *address, const char* hostname);

    bool sendData(const std::string &data) const;

    std::string recvData(std::string &redirect_link);

    
};


std::string buildGetHTTPReq(const char *host, const char *path);