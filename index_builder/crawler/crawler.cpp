
#include "crawler.h"
#include "LinuxGet.h"
#include "types.h"
#include <spdlog/spdlog.h>

Self::string Crawler::crawl(const Self::string &link) {
    /*
    1.) Check whether the link is HTTP or HTTPS
    2.) Depending on what sort of link we have, we send a GET request, and receive the response
    3.) Parse the response, so we need to extract the actual HTML
    4.) Return the HTML
    5.) If redirect link is received, repeat this process again
    */

    bool is_ssl = link[4] == 's';

    Self::string buffer;
    Self::string redirect_link = link;
    uint32_t redirects_followed = 0;
    failure_reason = "";

    while (!redirect_link.empty() && redirects_followed < redirect_limit) {
        LinkData<PreCrawlData>::ParseLink URL(redirect_link);
        for (size_t i = 0; i < ban_list.size(); ++i) {

            if (URL.path.substr(URL.path.size() - ban_list[i].size()) == ban_list[i]) {
                return "";
            }
        }

        auto addr_info = AddrInfoWrapper(URL.hostname.cstr(), URL.port.cstr());

        if (addr_info.status != 0) {
            SPDLOG_ERROR("getaddrinfo error: {}", gai_strerror(addr_info.status));
            return "";
        }

        try {
            auto conn_socket = SocketWrapper(is_ssl, &failure_reason);
            if (!conn_socket.connectToAddrInfo(addr_info.head_addr, URL.hostname.cstr())) {
                return "";
            }

            // Send a GET message.
            auto response = buildGetHTTPReq(URL.hostname.cstr(), URL.path.cstr());
            if (!conn_socket.sendData(response)) {
                return "";
            }

            // Read from the socket until there's no more data, copying it to
            // stdout.
            buffer = conn_socket.recvData(redirect_link);
            redirects_followed++;

        } catch (const std::runtime_error &e) {
            SPDLOG_ERROR("{}", e.what());
            return "";
        }
    }

    return buffer;
}
