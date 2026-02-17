#include <cstring>
#include <netdb.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <cassert>

#include "LinuxGetUrl.h"
#include <iostream>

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
        } else
            Port = "80"; // default to port 80 for HTTP

        if (*p)
            // Mark the end of the Host and Port.
            *p++ = 0;

        // Whatever remains is the Path.
        Path = p;
    } else
        Host = Path = p;
}

ParsedUrl::~ParsedUrl() { delete[] pathBuffer; }

SimpleTCPv4Socket::SimpleTCPv4Socket() : fd(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) {};

SimpleTCPv4Socket::~SimpleTCPv4Socket() {
    if (fd != -1) {
        close(fd);
    }
}

bool SimpleTCPv4Socket::connectToAddrInfo(addrinfo *address) {
    for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next) {
        std::cerr << "Will try to connect to socket" << std::endl;
        if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0) {
            return true;
        }
    }
    return false;
}

bool SimpleTCPv4Socket::sendData(const std::string &data) {
    size_t total = 0;
    const auto len = data.size();
    while (total < len) {
        ssize_t sent = send(fd, data.data() + total, len - total, 0);
        if (sent == -1) {
            if (errno == EINTR)
                continue;
            return false;
        }
        total += sent;
    }
    return true;
}

std::vector<char> SimpleTCPv4Socket::recvData() {

    std::string response_header;
    
    std::vector<char> content_buffer;

    char buf;


    while(!(response_header.size() >= 4 && (
    response_header[response_header.size()-1] == '\n' && 
    response_header[response_header.size()-2] == '\r' && 
    response_header[response_header.size()-3] == '\n' && 
    response_header[response_header.size()-4] == '\r'))) {
        recv(fd, &buf, 1, 0);
        response_header.push_back(buf);
    }

    //If the response is not a 200 OK, then we cannot process
    if(response_header.find("200 OK") == std::string::npos) {
        return content_buffer;
    }


    
    //Find Content-Length: xxxxx part of header
    size_t length_index = response_header.find("Content-Length: ");
    assert(length_index != std::string::npos);
    length_index += sizeof("Content-Length: ");

    size_t space_index = response_header.find_first_of(" \r\n", length_index);
    int content_length = std::stoi(std::string(response_header.begin() + length_index, response_header.begin() + space_index));

    
    content_buffer.resize(content_length);

    recv(fd, content_buffer.data(), content_length, MSG_WAITALL);

    return content_buffer;
}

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

std::string buildGetHTTPReq(const char *host, const char *path) {
    std::ostringstream oss;
    oss << "GET /" << path << " HTTP/1.1\r\n"
        << "Host: " << host << "\r\n"
        << "User-Agent: LinuxGetUrl/2.0 adahad@umich.edu (Linux)\r\n"
        << "Accept: */*\r\n"
        << "Accept-Encoding: identity\r\n"
        << "Connection: close\r\n\r\n";
    return oss.str(); // C++17 should do RVO
}
