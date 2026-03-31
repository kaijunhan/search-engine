
#include "crawler.h"
#include "LinuxGet.h"
#include "StringLib.h"
#include "types.h"
#include <spdlog/spdlog.h>

CrawlResult Crawler::crawl(const Self::string &link) {
    /*
    1.) Check whether the link is HTTP or HTTPS
    2.) Depending on what sort of link we have, we send a GET request, and receive the response
    3.) Parse the response, so we need to extract the actual HTML
    4.) Return the HTML
    5.) If redirect link is received, repeat this process again
    */

    // .woff2 is the longest file extension so far
    constexpr auto longest_ext = 6;
    auto crawlOneLink = [&](const Self::string &curr_link) -> CrawlResult {
        bool is_ssl = curr_link[4] == 's';
        ParsedUrl URL(curr_link); // parse
        if (!URL.valid) {         // check valid
            return {CrawlResult::Type::Error, "invalid URL"};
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
                        return {CrawlResult::Type::Error, "resource type banned"};
                    }
                    break;
                }
            }
        }
        auto addr_info = AddrInfoWrapper(URL.host.data(), URL.port.data());
        if (addr_info.status != 0 || addr_info.head_addr == nullptr) {
            return {CrawlResult::Type::Error, gai_strerror(addr_info.status)};
        }

        auto conn_socket = SocketWrapper(is_ssl);
        if (!conn_socket.connectToAddrInfo(addr_info.head_addr, URL.host.data())) {
            return {CrawlResult::Type::Error, "connect failure"};
        }

        auto request = buildGetHTTPReq(URL);
        if (!conn_socket.sendData(request)) {
            return {CrawlResult::Type::Error, "request failure"};
        }

        auto res = conn_socket.recvData();
        if (res.type == CrawlResult::Type::Redirect && !res.data.empty() && res.data[0] == '/') {
            // handle relative redirects by recreating full path
            Self::string redirect_link;
            redirect_link.reserve(URL.service.size() + 3 + URL.host.size() + res.data.size());
            redirect_link += URL.service;
            redirect_link += "://";
            redirect_link += URL.host;
            redirect_link += res.data;
            std::swap(res.data, redirect_link);
        }

        return res;
    };

    // call once, most links will return here
    CrawlResult res = crawlOneLink(link);
    if (res.type != CrawlResult::Type::Redirect) {
        return res;
    }
    // rarer case: redirects
    Self::string redirect = std::move(res.data);
    for (uint32_t redirects_followed = 1; redirects_followed < redirect_limit;
         ++redirects_followed) {
        SPDLOG_DEBUG("[crawler] attempting {} (redirect {}/{})", redirect.cstr(),
                     redirects_followed, redirect_limit);
        res = crawlOneLink(redirect);
        if (res.type != CrawlResult::Type::Redirect) {
            return res;
        }

        if (res.data == redirect) { // redirect loop
            return {CrawlResult::Type::Error, "redirect failure"};
        }

        redirect = std::move(res.data);
    }
    return {CrawlResult::Type::Error, "hit redirect limit"};
}
