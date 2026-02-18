
#include "crawler.h"
#include "LinuxGetSsl.h"
#include "LinuxGetUrl.h"
#include <iostream>

std::optional<std::string> Crawler::crawl(const std::string &link) {
    /*
    1.) Check whether the link is HTTP or HTTPS
    2.) Depending on what sort of link we have, we send a GET request, and receive the response
    3.) Parse the response, so we need to extract the actual HTML
    4.) Return the HTML
    */

    bool is_ssl = link[4] == 's';

    std::string buffer;

    if (is_ssl) {
        
        std::string redirect_link = link;

        while (!redirect_link.empty()) {
            
            ParsedUrlSSL url(redirect_link.c_str());

            auto addr_info = AddrInfoWrapper(url.Host, url.Port);

            if (addr_info.status != 0) {
                fprintf(stderr, "getaddrinfo error: %s\n", gai_strerror(addr_info.status));
                return std::nullopt;
            }
            auto ssl_socket = SSLTCPv4Socket();

            if (ssl_socket.fd == -1) {
                return std::nullopt;
            }
            // Connect the socket to the host address, and connect it to SSL
            if (!ssl_socket.connectToAddrInfo(addr_info.head_addr, url.Host)) {
                return std::nullopt;
            }

            // Send a GET message.
            auto response = buildGetHTTPReq(url.Host, url.Path);
            if (!ssl_socket.sendData(response)) {
                return std::nullopt;
            }

            // Read from the socket until there's no more data, copying it to
            // stdout.
            buffer = ssl_socket.recvData(redirect_link);
        }

        return buffer;
    } else {
        // Create a TCP/IP socket.
        ParsedUrl url(link.c_str());
        auto addr_info = AddrInfoWrapper(url.Host, url.Port);
        if (addr_info.status != 0) {
            fprintf(stderr, "getaddrinfo error: %s\n", gai_strerror(addr_info.status));
            return std::nullopt;
        }
        auto simple_socket = SimpleTCPv4Socket();
        if (simple_socket.fd == -1) {
            return std::nullopt;
        }

        // Connect the socket to the host address.
        if (!simple_socket.connectToAddrInfo(addr_info.head_addr)) {
            return std::nullopt;
        }

        // Send a GET message
        std::string get_message = buildGetHTTPReq(url.Host, url.Path);
        if (!simple_socket.sendData(get_message)) {
            return std::nullopt;
        }

        // Read from the socket until there's no more data, copying it to
        // stdout.
        return simple_socket.recvData();
    }
}
