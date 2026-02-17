#pragma once

#include <cstring>
#include <netdb.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

#include <iostream>


class ParsedUrl {
  public:
    const char *CompleteUrl;
    const char *Service, *Host, *Port, *Path;

    ParsedUrl(const char *url);

    ~ParsedUrl();

  private:
    char *pathBuffer;
};

class SimpleTCPv4Socket {
  public:
    const int fd;
    SimpleTCPv4Socket();
    ~SimpleTCPv4Socket();

    bool connectToAddrInfo(addrinfo *address);

    bool sendData(const std::string &data);

    std::vector<char> recvData();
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

std::string buildGetHTTPReq(const char *host, const char *path);

