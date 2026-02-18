
#include "crawler.h"
#include "LinuxGet.h"
#include <iostream>

std::optional<std::string> Crawler::crawl(const std::string &link) {
    /*
    1.) Check whether the link is HTTP or HTTPS
    2.) Depending on what sort of link we have, we send a GET request, and receive the response
    3.) Parse the response, so we need to extract the actual HTML
    4.) Return the HTML
    5.) If redirect link is received, repeat this process again
    */

    bool is_ssl = link[4] == 's';

    std::string buffer;

    std::string redirect_link = link;

    while (!redirect_link.empty()) {

        ParsedUrl url(redirect_link.c_str());

        auto addr_info = AddrInfoWrapper(url.Host, url.Port);

        if (addr_info.status != 0) {
            fprintf(stderr, "getaddrinfo error: %s\n", gai_strerror(addr_info.status));
            return std::nullopt;
        }
        auto conn_socket = SocketWrapper(is_ssl);

        if (conn_socket.fd == -1) {
            return std::nullopt;
        }
        // Connect the socket to the host address, and connect it to SSL
        if (!conn_socket.connectToAddrInfo(addr_info.head_addr, url.Host)) {
            return std::nullopt;
        }

        // Send a GET message.
        auto response = buildGetHTTPReq(url.Host, url.Path);
        if (!conn_socket.sendData(response)) {
            return std::nullopt;
        }

        // Read from the socket until there's no more data, copying it to
        // stdout.
        buffer = conn_socket.recvData(redirect_link);
    }

    return buffer;
}
