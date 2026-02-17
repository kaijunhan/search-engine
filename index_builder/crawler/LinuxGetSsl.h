// #pragma once

// #include <string.h>
// #include <unistd.h>
// #include <sys/types.h>
// #include <sys/socket.h>
// #include <netdb.h>
// #include <openssl/ssl.h>
// #include <sstream>

// #include <iostream>
// #include "LinuxGetUrl.h"


// class ParsedUrlSSH
// {
// public:
//     const char *CompleteUrl;
//     const char *Service, *Host, *Port, *Path;

//     ParsedUrlSSH(const char *url);

//     ~ParsedUrlSSH();

// private:
//     char *pathBuffer;
// };

// class SSLTCPv4Socket
// {
// public:
//     const int fd;
//     SSL_CTX *ssl_ctx;
//     SSL *ssl;
//     SSLTCPv4Socket();
//     ~SSLTCPv4Socket();

//     bool connectToAddrInfo(addrinfo *address, const char* hostname);

//     bool sendData(const std::string &data) const;

//     std::vector<char> recvData() const;
// };


// std::string buildGetHTTPReq(const char *host, const char *path);