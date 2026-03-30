
#include "crawler.h"
#include "LinuxGet.h"
#include "StringLib.h"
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

    Self::string redirect_link = link;
    uint32_t redirects_followed = 0;
    failure_reason = "";

    while (!redirect_link.empty() && redirects_followed < redirect_limit) {
        SPDLOG_DEBUG("[crawler] attempting {} (redirect {}/{})", redirect_link.cstr(),
                     redirects_followed, redirect_limit);
        bool is_ssl = redirect_link[4] == 's';
        ParsedUrl URL(redirect_link);
        if (!URL.valid) {
            failure_reason = "Invalid URL: " + redirect_link;
            return "";
        }
        // .woff2 is the longest so far
        constexpr auto longest_ext = 6;

        if (!URL.path.empty()) {
            int end = URL.path.size() - 1;
            for (int i = 0; i < longest_ext; ++i) {
                const auto curr_index = end - i;
                if (curr_index < 0) {
                    break;
                }
                if (URL.path[curr_index] == '.') {
                    auto resource_ext =
                        Self::string_view{URL.path.data() + curr_index, static_cast<size_t>(i + 1)};
                    if (ban_list.Find(resource_ext) != nullptr) {
                        failure_reason = "Resource banned";
                        return ""; // found a ban extension
                    }
                    break;
                }
            }
        }

        auto addr_info = AddrInfoWrapper(URL.host.data(), URL.port.data());

        if (addr_info.status != 0) {
            SPDLOG_ERROR("getaddrinfo error: {}", gai_strerror(addr_info.status));
            return "";
        }

        try {
            auto conn_socket = SocketWrapper(is_ssl, failure_reason);
            if (!conn_socket.connectToAddrInfo(addr_info.head_addr, URL.host.data())) {
                return "";
            }

            // Send a GET message.
            auto request = buildGetHTTPReq(URL);
            if (!conn_socket.sendData(request)) {
                return "";
            }

            auto [type, buffer] = conn_socket.recvData();
            switch (type) {
            case CrawlResult::Type::Content:
                return buffer;
            case CrawlResult::Type::Error:
                return "";
            default: // Redirect case
                break;
            }
            if (redirect_link == buffer || buffer.empty()) {
                return "";
            }
            if (buffer[0] == '/') {
                // relative path was given, regen absolute path
                Self::string redirect_link = Self::string(URL.service.data(), URL.service.size());
                redirect_link += "://";
                redirect_link += Self::string(URL.host);
                redirect_link += buffer;
            } else {
                redirect_link = buffer;
            }
            redirects_followed++;
        } catch (const std::runtime_error &e) {
            SPDLOG_ERROR("{}", e.what());
            return "";
        }
    }

    return "";
}
