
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

    // .woff2 is the longest file extension so far
    constexpr auto longest_ext = 6;
    failure_reason = "";

    auto crawlOneLink = [&](const Self::string &curr_link) -> CrawlResult {
        bool is_ssl = curr_link[4] == 's';
        ParsedUrl URL(curr_link); // parse
        if (!URL.valid) {         // check valid
            failure_reason = "Invalid URL: " + curr_link;
            return {};
        }

        // check for bans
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
                        return {}; // found a ban extension
                    }
                    break;
                }
            }
        }
        auto addr_info = AddrInfoWrapper(URL.host.data(), URL.port.data());
        if (addr_info.status != 0 || addr_info.head_addr == nullptr) {
            SPDLOG_ERROR("getaddrinfo error: {}", gai_strerror(addr_info.status));
            return {};
        }

        auto conn_socket = SocketWrapper(is_ssl, failure_reason);
        if (!conn_socket.connectToAddrInfo(addr_info.head_addr, URL.host.data())) {
            return {};
        }

        // Send a GET message.
        auto request = buildGetHTTPReq(URL);
        if (!conn_socket.sendData(request)) {
            return {};
        }
        auto res = conn_socket.recvData();
        if (res.type == CrawlResult::Type::Redirect) {
            // check if relative path given and regen the full path
            if (!res.data.empty() && res.data[0] == '/') {
                Self::string redirect_link;
                redirect_link.reserve(URL.service.size() + 3 + URL.host.size() + res.data.size());
                redirect_link += URL.service;
                redirect_link += "://";
                redirect_link += URL.host;
                redirect_link += res.data;
                std::swap(res.data, redirect_link);
            }
        }
        return res;
    };

    // call once, most links will return here
    CrawlResult res = crawlOneLink(link);
    switch (res.type) {
    case CrawlResult::Type::Content:
        return std::move(res.data);
    case CrawlResult::Type::Error:
        return "";
    default: // Redirect case
        break;
    }
    // rarer case: redirects
    Self::string redirect = std::move(res.data);
    for (uint32_t redirects_followed = 1; redirects_followed < redirect_limit;
         ++redirects_followed) {
        SPDLOG_DEBUG("[crawler] attempting {} (redirect {}/{})", redirect.cstr(),
                     redirects_followed, redirect_limit);
        res = crawlOneLink(redirect);
        switch (res.type) {
        case CrawlResult::Type::Content:
            return std::move(res.data);
        case CrawlResult::Type::Error:
            return "";
        default:
            if (res.data == redirect) {
                return ""; // redirect loop
            }
            redirect = std::move(res.data);
        }
    }
    return "";
}
