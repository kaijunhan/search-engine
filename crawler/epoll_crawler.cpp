#include "epoll_crawler.h"
#include "Common.h"
#include "LinuxGet.h"
#include "Robots.h"
#include "StringLib.h"
#include "circular_buffer.h"
#include "config.h"
#include "epoll.h"
#include "frontier_store.h"
#include "lock.h"
#include "robots_cache.h"
#include "smart_ptr.h"
#include "types.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <openssl/err.h>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <sys/epoll.h>

EpollCrawler::EpollCrawler(int tid, SharedState &state, SharedEpollState &epoll_state,
                           int refill_fd, std::atomic<bool> &refill_flag, int max_inflight)
    : EpollLoop(max_inflight), tid(tid), shared_state(state), epoll_state(epoll_state),
      refill_requested(refill_flag), wait_trigger(-1), max_inflight(max_inflight),
      refill_fd(refill_fd), total_buffered_bytes(0),
      connections([](const int a, const int b) { return a == b; },
                  [](const int key) { return static_cast<uint64_t>(std::hash<int>{}(key)); },
                  max_inflight * 2),
      ban_list([](const Self::string_view &a, const Self::string_view &b) { return a == b; },
               [](const Self::string_view &key) { return strHash(key); },
               num_file_extensions * 1.5),
      ranked(max_inflight) {
    SPDLOG_INFO("[EpollCrawler][tid={}] started", tid);
    for (const auto &ext :
         {".3g2",  ".3gp", ".7z",   ".aac",  ".abw",  ".arc",  ".avi",  ".azw",   ".bin",   ".bz",
          ".bz2",  ".csh", ".css",  ".csv",  ".doc",  ".docx", ".eot",  ".epub",  ".gif",   ".ico",
          ".ics",  ".jar", ".jpeg", ".jpg",  ".js",   ".json", ".mid",  ".midi",  ".mpeg",  ".mpkg",
          ".odp",  ".ods", ".odt",  ".oga",  ".ogv",  ".ogx",  ".otf",  ".pdf",   ".png",   ".ppt",
          ".pptx", ".rar", ".rtf",  ".sh",   ".svg",  ".swf",  ".tar",  ".tif",   ".tiff",  ".ts",
          ".ttf",  ".vsd", ".wav",  ".weba", ".webm", ".webp", ".woff", ".woff2", ".xhtml", ".xls",
          ".xlsx", ".xml", ".xul",  ".zip"}) {
        ban_list.insert(ext);
    }

    wait_trigger = eventfd(0, EFD_CLOEXEC);
    if (wait_trigger < 0) {
        throw std::runtime_error("eventfd failed for wait_trigger");
    }
}

Self::string EpollCrawler::makeConnectionCacheKey(bool is_ssl, const Self::string_view &host,
                                                  const Self::string_view &port) {
    Self::string key;
    key.reserve(host.size() + port.size() + 10);
    key += is_ssl ? "https" : "http";
    key.append("\0", 1);
    key += host;
    key.append("\0", 1);
    key += port;
    return key;
}

EpollCrawler::~EpollCrawler() { ::close(wait_trigger); }

void EpollCrawler::stop() {
    SPDLOG_INFO("[EpollCrawler][tid={}] stop requested", tid);
    EpollLoop::stop();
    EpollLoop::wake();
}

void EpollCrawler::onReadable(int fd) {
    auto *entry = connections.Find(fd);
    if (entry == nullptr) {
        drop(fd);
        return;
    }
    auto &r = entry->value;
    switch (r.state) {
    case NetworkStates::SSLHandshake:
        handshake(fd, r);
        break;
    case NetworkStates::ReadingHeader:
        readHeader(fd, r);
        break;
    case NetworkStates::ReadingBody:
        readBody(fd, r);
        break;
    default:
        break;
    }
}

void EpollCrawler::onWritable(int fd) {
    auto *entry = connections.Find(fd);
    if (entry == nullptr) {
        drop(fd);
        return;
    }
    auto &req = entry->value;
    switch (req.state) {
    case NetworkStates::Connecting:
        connect(fd, req);
        break;
    case NetworkStates::SSLHandshake:
        handshake(fd, req);
        break;
    case NetworkStates::Sending:
        send(fd, req);
        break;
    default:
        break;
    }
}

void EpollCrawler::onError(int fd) { drop(fd); }

void EpollCrawler::onIdle() {
    drainPendingResults();
    spawnPending();
}

void EpollCrawler::drop(int fd) {
    auto *entry = connections.Find(fd);
    if (entry) {
        auto &r = entry->value;
        size_t bytes = r.response_header.size() + r.response_body.size();
        total_buffered_bytes -= std::min(total_buffered_bytes, bytes);
    }
    remove(fd);            // unregister from epoll
    connections.erase(fd); // destructor closes socket + SSL
}

bool EpollCrawler::isBanned(const ParsedUrl &URL) {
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
                if (ban_list.contains(resource_ext)) {
                    return true;
                }
                break;
            }
        }
    }
    return false;
}

void EpollCrawler::createInFlightRequest(DiscoveredLink &&discovered_link, int redirect_count) {
    assert(discovered_link.link.size() &&
           discovered_link.getLinkTier() != LinkTierList::Valid_Count);
    if (discovered_link.getLinkTier() == LinkTierList::Discard) {
        return;
    }
    if (discovered_link.data.dist_from_seed > max_seed_dist_depth) {
        return;
    }

    ParsedUrl URL(discovered_link.link);
    if (!URL.valid || isBanned(URL)) {
        return;
    }

    bool is_ssl = discovered_link.link[4] == 's';

    // check for robots
    {
        Self::LockGuard guard(epoll_state.robots_cache.mutex);
        auto entry = epoll_state.robots_cache.find(URL.host);
        if (entry == nullptr) {
            // no robots, make one
            RobotsCache::Entry new_entry(URL.host, max_pending_robots_queue);
            new_entry.pending_robots.push(discovered_link);
            epoll_state.robots_cache.insert(std::move(new_entry));
            guard.unlock(); // need this to prevent deadlock
            createRobotsRequest(std::move(URL), std::move(discovered_link), is_ssl, redirect_count);
            return;
        }
        if (entry->isPending()) {
            if (entry->pending_robots.size() >= max_pending_robots_queue) {
                shared_state.frontier_store.insert(discovered_link);
                return;
            }
            entry->pending_robots.push(std::move(discovered_link));
            return;
        }
        if (entry->reject_all) {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] robots reject_all url={}", tid,
                         discovered_link.link.cstr());

            return;
        }
        if (!entry->isAllowed(URL.path)) {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] robots disallowed url={}", tid,
                         discovered_link.link.cstr());
            return;
        }
    }

    auto cache_key = makeConnectionCacheKey(is_ssl, URL.host, URL.port);
    ConnectionCache::Entry pooled_entry;

    {
        Self::LockGuard guard(epoll_state.connection_cache.mutex);
        if (epoll_state.connection_cache.take(cache_key, pooled_entry) && pooled_entry.socket) {
            guard.unlock();
            int fd = pooled_entry.socket->fd;
            Self::string request = buildGetHTTPReq(URL);

            auto *inflight_entry = connections.emplace(
                fd, false, std::move(discovered_link), std::move(URL), redirect_count,
                std::move(pooled_entry.socket), NetworkStates::Sending, std::move(request));
            if (inflight_entry == nullptr) {
                SPDLOG_ERROR(
                    "[EpollCrawler][tid={}] failed to emplace reused fd={} connections.size={}",
                    tid, fd, connections.size());
                return;
            }
            add(fd, EPOLLOUT, DefaultFdType::Default);
            SPDLOG_DEBUG("[EpollCrawler][tid={}] connection reused: [{}]", tid,
                         inflight_entry->value.link.link.data());
            return;
        }
    }

    Self::UniquePtr<SocketWrapper> socket_wrapper(new SocketWrapper(is_ssl));
    int fd = socket_wrapper->fd;

    bool connected = false;
    uint32_t cached = 0;
    {
        Self::LockGuard guard(epoll_state.dns_cache.mutex);
        cached = epoll_state.dns_cache.find(URL.host);
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);

    if (cached != 0) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(atoi(URL.port.data()));
        addr.sin_addr.s_addr = cached;

        int ret = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
        if (ret == 0 || errno == EINPROGRESS) {
            connected = true;
        }
    } else {
        AddrInfoWrapper addr_info(URL.host.data(), URL.port.data());
        if (addr_info.status != 0 || !addr_info.head_addr) {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] DNS resolve failed host={} port={} status={}", tid,
                         URL.host.data(), URL.port.data(), addr_info.status);
            return;
        }

        for (addrinfo *curr = addr_info.head_addr; curr != nullptr; curr = curr->ai_next) {
            int ret = ::connect(fd, curr->ai_addr, curr->ai_addrlen);
            if (ret == 0 || errno == EINPROGRESS) {
                connected = true;
                auto *ipv4 = reinterpret_cast<sockaddr_in *>(curr->ai_addr);
                {
                    Self::LockGuard guard(epoll_state.dns_cache.mutex);
                    epoll_state.dns_cache.insert(URL.host, ipv4->sin_addr.s_addr);
                }
                break;
            }
            SPDLOG_WARN("[EpollCrawler][tid={}] connect failed for {}: {}", tid, URL.host.data(),
                        strerror(errno));
        }
    }

    if (!connected) {
        SPDLOG_DEBUG("[EpollCrawler][tid={}] unable to connect host={} port={}", tid,
                     URL.host.data(), URL.port.data());
        return;
    }

    Self::string request = buildGetHTTPReq(URL);

    SPDLOG_DEBUG("[EpollCrawler] queued request fd={} host={} path={}", fd, URL.host.data(),
                 URL.path.empty() ? "None" : URL.path.data());

    auto *entry = connections.emplace(fd, false, std::move(discovered_link), std::move(URL),
                                      redirect_count, std::move(socket_wrapper),
                                      NetworkStates::Connecting, std::move(request));
    if (entry == nullptr) {
        SPDLOG_ERROR("[EpollCrawler][tid={}] failed to emplace fd={} connections.size={}", tid, fd,
                     connections.size());
        return;
    }
    add(fd, EPOLLOUT, DefaultFdType::Default);
}

void EpollCrawler::handshake(int fd, InFlightRequest &req) {
    req.state = NetworkStates::SSLHandshake;
    int rc = SSL_connect(req.socket_wrapper->ssl);
    if (rc == 1) {
        req.state = NetworkStates::Sending;
        mod(fd, EPOLLOUT);
        return;
    }
    switch (SSL_get_error(req.socket_wrapper->ssl, rc)) {
    case SSL_ERROR_WANT_READ:
        mod(fd, EPOLLIN);
        return;
    case SSL_ERROR_WANT_WRITE:
        mod(fd, EPOLLOUT);
        return;
    default:
        SPDLOG_DEBUG("[EpollCrawler][tid={}] ssl handshake failed fd={} err={}", tid, fd,
                     SSL_get_error(req.socket_wrapper->ssl, rc));
        drop(fd);
        return;
    }
}

void EpollCrawler::readHeader(int fd, InFlightRequest &req) {
    char buf[512];
    int index = 0;
    while (true) {
        int n = req.socket_wrapper->recv_wrapper(buf, sizeof(buf));
        if (n > 0) {
            // we have data
            auto &buffer = req.response_header;
            buffer.append(buf,
                          n); // unfortunately we have to search buffer and not buf
                              // since header can be read in different chunks
            if (req.response_header.size() > InFlightRequest::MAX_BYTES_ALLOWED) [[unlikely]] {
                SPDLOG_WARN(
                    "[EpollCrawler][tid={}] dropping connection [{}]: MAX_BYTES_ALLOWED exceeded",
                    tid, Self::string(req.url.host + '/' + req.url.path).cstr());
                drop(fd);
                return;
            }
            // header can appear anywhere from [size - (n+3), size)
            char expected = '\r';
            int consecutive = 0;
            size_t curr = buffer.size() > (n + 3) ? buffer.size() - (n + 3) : 0;
            for (; curr < buffer.size(); ++curr) {
                if (buffer[curr] == expected) {
                    ++consecutive;
                    expected = expected == '\r' ? '\n' : '\r';
                    if (consecutive == 4) {
                        parseHeader(fd, req, static_cast<int>(curr + 1)); // found it
                        return;
                    }
                } else {
                    consecutive = 0;
                    expected = '\r';
                }
            }
        } else {
            int err =
                req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n) : errno;
            if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                return;
            }
            // log the actual error
            if (req.socket_wrapper->is_ssl) {
                unsigned long ssl_err = ERR_peek_last_error();
                char err_buf[256] = {0};
                ERR_error_string_n(ssl_err, err_buf, sizeof(err_buf));
                SPDLOG_DEBUG("[EpollCrawler][tid={}] dropping [{}]: SSL err={} ({})", tid,
                             Self::string(req.url.host + '/' + req.url.path).cstr(), err, err_buf);
            } else {
                SPDLOG_DEBUG("[EpollCrawler][tid={}] dropping [{}]: errno={} ({})", tid,
                             Self::string(req.url.host + '/' + req.url.path).cstr(), err,
                             strerror(err));
            }
            drop(fd);
            return;
        }
    }
}

void EpollCrawler::parseHeader(int fd, InFlightRequest &req, int body_offset) {
    assert(body_offset >= 0 && req.response_header.size() - body_offset < 512);
    req.response_body.reserve(req.response_header.size());
    req.response_body.append(req.response_header.data() + body_offset,
                             req.response_header.size() - body_offset);
    req.response_header.resize(body_offset);
    req.parsed_header = HttpHeaderParser(std::move(req.response_header));

    if (!req.parsed_header->valid) {
        drop(fd);
        return;
    }

    if (req.is_robot) {
        if (req.parsed_header->status_code == HttpResponseCode::NOT_FOUND ||
            req.parsed_header->status_code == HttpResponseCode::GONE) {
            CircularBuffer<DiscoveredLink> to_requeue;
            {
                Self::LockGuard guard(epoll_state.robots_cache.mutex);
                auto entry = epoll_state.robots_cache.find(req.url.host);
                if (entry == nullptr) [[unlikely]] {
                    epoll_state.robots_cache.insert(
                        RobotsCache::Entry{req.url.host, 0, Self::UniquePtr<RobotsTxt>(), true});
                } else {
                    to_requeue = std::move(entry->pending_robots);
                    entry->allow_all = true;
                }
            }
            while (to_requeue.size() > 0) {
                shared_state.selection_queues.insert(to_requeue.pull());
            }
            drop(fd);
            return;
        }
        // handle redirects for robots
        switch (req.parsed_header->status_code) {
        case HttpResponseCode::MOVED_PERMANENTLY:
        case HttpResponseCode::MOVED_TEMPORARILY:
        case HttpResponseCode::SEE_OTHER:
        case HttpResponseCode::TEMPORARY_REDIRECT:
            if (!req.parsed_header->location.empty() &&
                req.redirect_count < robots_redirect_limit) {
                Self::string next = req.parsed_header->location;
                if (req.parsed_header->location[0] == '/') {
                    Self::string abs_path;
                    abs_path += req.socket_wrapper->is_ssl ? "https://" : "http://";
                    abs_path += req.url.host;
                    abs_path += req.parsed_header->location;
                    next = std::move(abs_path);
                } else if (next.find(req.url.host) == Self::string::npos ||
                           next.find("robots.txt") == Self::string::npos) {
                    // cross-domain redirect — deny
                    invalidateRobots(req.url.host);
                    drop(fd);
                    return;
                }
                int next_redirect = req.redirect_count + 1;
                DiscoveredLink link = std::move(req.link);
                link.link = std::move(next);
                drop(fd);
                SPDLOG_DEBUG("[EpollCrawler][tid={}] robots redirect fd={} -> {}", tid, fd,
                             link.link.cstr());
                ParsedUrl next_url(link.link);
                if (!next_url.valid) {
                    invalidateRobots(next_url.host);
                    return;
                }
                bool next_ssl = link.link[4] == 's';
                createRobotsRequest(std::move(next_url), std::move(link), next_ssl, next_redirect);
            } else {
                // redirect limit exceeded
                invalidateRobots(req.url.host);
                drop(fd);
            }
            return;
        case HttpResponseCode::OK:
            break; // continue to ReadingBody
        default:
            // 5xx, 403, 429 etc — deny all
            SPDLOG_DEBUG("[EpollCrawler][tid={}] robots non-200 host={}", tid, req.url.host.data());
            invalidateRobots(req.url.host);
            drop(fd);
            return;
        }
    } else {
        switch (req.parsed_header->status_code) {
        case HttpResponseCode::MOVED_PERMANENTLY:
        case HttpResponseCode::MOVED_TEMPORARILY:
        case HttpResponseCode::SEE_OTHER:
        case HttpResponseCode::TEMPORARY_REDIRECT:
            if (!req.parsed_header->location.empty() && req.redirect_count < redirect_limit) {
                Self::string next = req.parsed_header->location;
                if (req.parsed_header->location[0] == '/') { // relative redirect
                    Self::string abs_path;
                    abs_path += req.socket_wrapper->is_ssl ? "https://" : "http://";
                    abs_path += req.url.host;
                    abs_path += req.parsed_header->location;
                    next = std::move(abs_path);
                }
                int next_redirect = req.redirect_count + 1;
                DiscoveredLink link = std::move(req.link);
                link.link = std::move(next);
                drop(fd);
                if (link.getLinkTier() != LinkTierList::Discard) {
                    createInFlightRequest(std::move(link), next_redirect);
                }
            } else {
                drop(fd);
            }
            return;
        case HttpResponseCode::OK:
            break;
        case HttpResponseCode::TOO_MANY_REQUESTS:
            static thread_local size_t rate_limited_count = 0;
            rate_limited_count++;
            if (rate_limited_count % 1000 == 0) {
                rate_limited_count = 0;
                SPDLOG_INFO("[EpollCrawler][tid={}] Crawler has been rate limited on link: {}", tid,
                            req.link.link.cstr());
            }
            {
                Self::LockGuard guard(shared_state.host_penalty_cache.mutex);
                shared_state.host_penalty_cache.forceRefresh(req.link.getHostname());
            }
            [[fallthrough]];
        default:
            drop(fd);
            return;
        }
        if (req.parsed_header->content_type == ContentType::Unknown) {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] non-html/xml content dropped fd={}", tid, fd);
            drop(fd);
            return;
        }
    }

    req.state = NetworkStates::ReadingBody;
    mod(fd, EPOLLIN);
    if (!req.response_body.empty()) {
        readBody(fd, req);
    }
}

void EpollCrawler::readBody(int fd, InFlightRequest &req) {
    auto &parsed_header = *req.parsed_header;
    char buf[4096];
    const size_t body_limit =
        req.is_robot ? max_robot_file_len : InFlightRequest::MAX_BYTES_ALLOWED;

    const auto logSslOrErrno = [&](const char *context, int n) {
        int err = req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n) : errno;
        if (req.socket_wrapper->is_ssl) {
            unsigned long ssl_err = ERR_peek_last_error();
            char err_buf[256] = {0};
            ERR_error_string_n(ssl_err, err_buf, sizeof(err_buf));
            SPDLOG_DEBUG("[EpollCrawler][tid={}] {} drop [{}]: SSL err={} ({})", tid, context,
                         Self::string(req.url.host + '/' + req.url.path).cstr(), err, err_buf);
        } else {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] {} drop [{}]: errno={} ({})", tid, context,
                         Self::string(req.url.host + '/' + req.url.path).cstr(), err,
                         strerror(err));
        }
    };

    // transfer-encoding takes priority over content-length
    if (!parsed_header.transfer_encoding.empty()) {
        if (parsed_header.transfer_encoding == "chunked") {
            while (true) {
                int n = req.socket_wrapper->recv_wrapper(buf, sizeof(buf));
                if (n > 0) {
                    req.response_body.append(buf, n);
                    if (req.response_body.size() > body_limit) {
                        SPDLOG_DEBUG("[EpollCrawler][tid={}] readBody(chunked) drop [{}]: body "
                                     "exceeded limit {} > {}",
                                     tid, Self::string(req.url.host + '/' + req.url.path).cstr(),
                                     req.response_body.size(), body_limit);
                        if (req.is_robot) {
                            invalidateRobots(req.url.host);
                        }
                        drop(fd);
                        return;
                    }

                    size_t size = req.response_body.size();
                    if (size >= 5 && req.response_body[size - 5] == '0' &&
                        req.response_body[size - 4] == '\r' &&
                        req.response_body[size - 3] == '\n' &&
                        req.response_body[size - 2] == '\r' &&
                        req.response_body[size - 1] == '\n') {
                        queueResults(fd, req, EncodingType::Chunked);
                        return;
                    }
                } else {
                    int err = req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n)
                                                         : errno;
                    if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                        return;
                    }
                    logSslOrErrno("readBody(chunked)", n);
                    drop(fd);
                    return;
                }
            }

        } else if (parsed_header.transfer_encoding == "gzip") {
            while (true) {
                int n = req.socket_wrapper->recv_wrapper(buf, sizeof(buf));
                if (n > 0) {
                    req.response_body.append(buf, n);
                    if (req.response_body.size() > body_limit) {
                        SPDLOG_DEBUG("[EpollCrawler][tid={}] readBody(gzip) drop [{}]: body "
                                     "exceeded limit {} > {}",
                                     tid, Self::string(req.url.host + '/' + req.url.path).cstr(),
                                     req.response_body.size(), body_limit);
                        if (req.is_robot) {
                            invalidateRobots(req.url.host);
                        }
                        drop(fd);
                        return;
                    }
                } else if (n == 0) {
                    queueResults(fd, req, EncodingType::Gzip);
                    return;
                } else {
                    int err = req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n)
                                                         : errno;
                    if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                        return;
                    }
                    logSslOrErrno("readBody(gzip)", n);
                    drop(fd);
                    return;
                }
            }

        } else {
            SPDLOG_DEBUG(
                "[EpollCrawler][tid={}] readBody drop [{}]: unknown transfer-encoding '{}'", tid,
                Self::string(req.url.host + '/' + req.url.path).cstr(),
                Self::string(parsed_header.transfer_encoding).cstr());
            drop(fd);
            return;
        }
    }

    // content-length path
    if (parsed_header.content_length > 0) {
        auto content_length = parsed_header.content_length;
        if (content_length >= body_limit) {
            SPDLOG_DEBUG("[EpollCrawler][tid={}] readBody(content-length) drop [{}]: "
                         "content_length {} >= body_limit {}",
                         tid, Self::string(req.url.host + '/' + req.url.path).cstr(),
                         content_length, body_limit);
            if (req.is_robot)
                invalidateRobots(req.url.host);
            drop(fd);
            return;
        }

        // may have overflow bytes from header
        int bytes_recv = req.bytes > 0 ? req.bytes : req.response_body.size();
        if (req.bytes == 0) {
            // first entry: account for the full allocation
            req.response_body.resize(content_length);
        }
        if (bytes_recv >= content_length) {
            queueResults(fd, req, EncodingType::None);
            return;
        }

        while (bytes_recv < content_length) {
            int n = req.socket_wrapper->recv_wrapper(req.response_body.data() + bytes_recv,
                                                     content_length - bytes_recv);
            if (n > 0) {
                bytes_recv += n;
            } else {
                int err =
                    req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n) : errno;
                if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                    req.bytes = bytes_recv;
                    return;
                }
                logSslOrErrno("readBody(content-length)", n);
                drop(fd);
                return;
            }
        }
        queueResults(fd, req, EncodingType::None);
        return;
    }

    // no content-length or transfer-encoding
    SPDLOG_DEBUG(
        "[EpollCrawler][tid={}] readBody drop [{}]: no content-length or transfer-encoding", tid,
        Self::string(req.url.host + '/' + req.url.path).cstr());
    drop(fd);
}
void EpollCrawler::connect(int fd, InFlightRequest &req) {
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) {
        SPDLOG_WARN("[EpollCrawler][tid={}] connect failed for {}: {}", tid, req.url.host.data(),
                    strerror(err));
        drop(fd);
        return;
    }

    if (req.socket_wrapper->is_ssl) {
        SSL_set_tlsext_host_name(req.socket_wrapper->ssl, req.url.host.data());
        req.state = NetworkStates::SSLHandshake;
        mod(fd, EPOLLOUT);
    } else {
        req.state = NetworkStates::Sending;
        mod(fd, EPOLLOUT);
    }
}

void EpollCrawler::send(int fd, InFlightRequest &req) {
    const auto len = req.request.size();
    while (req.bytes < len) {
        int sent = req.socket_wrapper->send_wrapper(req.request.data() + req.bytes,
                                                    req.request.size() - req.bytes);
        if (sent > 0) {
            req.bytes += sent;
        } else if (sent == 0) {
            drop(fd);
            return;
        } else {
            int err =
                req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, sent) : errno;
            if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                return;
            }
            drop(fd);
            return;
        }
    }
    req.bytes = 0;
    req.state = NetworkStates::ReadingHeader;
    mod(fd, EPOLLIN);
}

void EpollCrawler::queueResults(int fd, InFlightRequest &req, EncodingType enc_type) {
    // capture before any moves empty the buffers
    const size_t buffered = req.response_header.size() + req.response_body.size();

    if (req.is_robot) {
        if (enc_type == EncodingType::Chunked && !chunkedDecode(req.response_body)) {
            SPDLOG_WARN("[EpollCrawler][tid={}] failed to decode chunked robots fd={}", tid, fd);
            invalidateRobots(req.url.host);
            drop(fd);
            return;
        }
        if (req.response_body.size() > max_robot_file_len) {
            SPDLOG_WARN("[EpollCrawler][tid={}] dropping long len={} robots fd={}", tid,
                        req.response_body.size(), fd);
            invalidateRobots(req.url.host);
            drop(fd);
            return;
        }
        static thread_local size_t robots_fetched_count = 0;
        robots_fetched_count++;
        if (robots_fetched_count % 1000 == 0) {
            robots_fetched_count = 0;
            SPDLOG_INFO("[EpollCrawler][tid={}] robots.txt fetched fd={} host={} bytes={}", tid, fd,
                        req.url.host.data(), req.response_body.size());
        }
        auto robots = Self::UniquePtr<RobotsTxt>(new RobotsTxt(
            reinterpret_cast<const Utf8 *>(req.response_body.data()), req.response_body.size()));
        for (const auto &sm : robots->sitemap) {
            if (sm.size() == 0 || sm.size() > MAX_URL_LENGTH_ALLOWED) [[unlikely]] {
                continue;
            }
            if (sm[0] == '/') [[unlikely]] {
                // assume relative link
                const auto sm_link = "https://" + req.url.host + sm;
                if (sm_link.size() > MAX_URL_LENGTH_ALLOWED) {
                    continue;
                }
                {
                    // add to store so we don't parse again next time
                    Self::LockGuard guard(shared_state.frontier_bloom_mutex);
                    if (shared_state.frontier_bloom_filter.contains(sm_link)) {
                        break;
                    }
                    shared_state.frontier_bloom_filter.insert(sm_link);
                }
                shared_state.selection_queues.insert(DiscoveredLink{{0}, sm_link});
            } else if (sm.startsWith("https://")) {
                {
                    Self::LockGuard guard(shared_state.frontier_bloom_mutex);
                    if (shared_state.frontier_bloom_filter.contains(sm)) {
                        break;
                    }
                    shared_state.frontier_bloom_filter.insert(sm);
                }
                shared_state.selection_queues.insert(DiscoveredLink{{0}, sm});
            }
        }
        CircularBuffer<DiscoveredLink> to_requeue;
        {
            Self::LockGuard guard(epoll_state.robots_cache.mutex);
            auto entry = epoll_state.robots_cache.find(req.url.host);
            if (entry == nullptr) [[unlikely]] {
                epoll_state.robots_cache.insert(
                    RobotsCache::Entry{req.url.host, std::move(robots)});
            } else {
                // move in robots, move out pending
                entry->robots = std::move(robots);
                to_requeue = std::move(entry->pending_robots);
            }
        }
        while (to_requeue.size() > 0) {
            shared_state.selection_queues.insert(to_requeue.pull());
        }
    } else {
        static thread_local size_t page_fetched_count = 0;
        page_fetched_count++;
        if (page_fetched_count % 1000 == 0) {
            page_fetched_count = 0;
            SPDLOG_INFO("[EpollCrawler][tid={}] page fetched fd={} url={} bytes={}", tid, fd,
                        req.link.link.cstr(), req.response_body.size());
        }
        pushResult(EPollCrawlResult{enc_type, req.parsed_header->content_type, std::move(req.link),
                                    std::move(req.response_body)});
    }

    total_buffered_bytes -= std::min(total_buffered_bytes, buffered);

    if (req.parsed_header.has_value() && req.parsed_header->connection_close) {
        SPDLOG_DEBUG("[EpollCrawler][tid={}] connection closed [{}]", tid, req.url.host.data());
        remove(fd);
        connections.erase(fd);
        return;
    }
    SPDLOG_DEBUG("[EpollCrawler][tid={}] connection kept-alive [{}]", tid, req.url.host.data());

    auto origin_key =
        makeConnectionCacheKey(req.socket_wrapper->is_ssl, req.url.host, req.url.port);
    {
        Self::LockGuard guard(epoll_state.connection_cache.mutex);
        epoll_state.connection_cache.insert(origin_key, std::move(req.socket_wrapper));
    }
    remove(fd);
    connections.erase(fd);
}

void EpollCrawler::drainPendingResults() {
    while (pending_results.size() > 0) {
        int target = pickSmallestResultQueue();
        auto &q = shared_state.result_queues.queues[target];
        Self::LockGuard guard(q.mutex);
        if (q.results.size() >= max_result_queue_size) {
            static thread_local size_t result_queue_full_count = 0;
            result_queue_full_count++;
            if (result_queue_full_count % 1000 == 0) {
                result_queue_full_count = 0;
                SPDLOG_INFO(
                    "[EpollCrawler][tid={}] result queue full (drainPending) for worker={} url={}",
                    tid, target, pending_results[0].link.link.cstr());
            }
            return;
        }
        q.results.push(std::move(pending_results[0]));
        pending_results.pop();
        q.approx_size.fetch_add(1, std::memory_order_relaxed);
        q.cv.signal();
    }
}

void EpollCrawler::spawnPending() {
    // pull from selection queue and create InFlightRequests
    // may need to request from main to refill
    const size_t effective_max = max_in_flight_epoll > pending_results.size()
                                     ? max_in_flight_epoll - pending_results.size()
                                     : 0;
    for (size_t i = connections.size(); i < effective_max; ++i) {
        auto next = shared_state.selection_queues.getNext();
        if (!next.has_value()) {
            if (!refill_requested.exchange(true, std::memory_order_acq_rel)) {
                SPDLOG_DEBUG("[EpollCrawler] selection queues empty, requesting refill");
                uint64_t val = 1;
                write(refill_fd, &val, sizeof(val));
            }
            break;
        }
        createInFlightRequest(std::move(next.value()), 0);
    }
}

void EpollCrawler::run() {
    EpollLoop::run();
    SPDLOG_DEBUG("[EpollCrawler][tid={}] dropping {} remaining connections", tid,
                 connections.size());
    for (auto it = connections.begin(); it != connections.end(); ++it) {
        remove(it->key); // NOTE: can't use drop since that erases from connections too
    }
    connections.clear();
    SPDLOG_INFO("[EpollCrawler][tid={}] dropped remaining connections, exiting", tid);
}

void EpollCrawler::createRobotsRequest(ParsedUrl &&URL, DiscoveredLink &&discovered_link,
                                       bool is_ssl, int redirect_count) {

    uint32_t cached_ip = 0;
    {
        Self::LockGuard guard(epoll_state.dns_cache.mutex);
        cached_ip = epoll_state.dns_cache.find(URL.host);
    }

    Self::UniquePtr<SocketWrapper> socket_wrapper(new SocketWrapper(is_ssl));
    int fd = socket_wrapper->fd;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);

    bool connected = false;
    if (cached_ip != 0) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(atoi(URL.port.data()));
        addr.sin_addr.s_addr = cached_ip;
        int ret = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
        if (ret == 0 || errno == EINPROGRESS) {
            connected = true;
        }
    } else {
        AddrInfoWrapper addr_info(URL.host.data(), URL.port.data());
        if (addr_info.status == 0) {
            for (addrinfo *curr = addr_info.head_addr; curr != nullptr; curr = curr->ai_next) {
                int ret = ::connect(fd, curr->ai_addr, curr->ai_addrlen);
                if (ret == 0 || errno == EINPROGRESS) {
                    connected = true;
                    auto *ipv4 = reinterpret_cast<sockaddr_in *>(curr->ai_addr);
                    {
                        Self::LockGuard guard(epoll_state.dns_cache.mutex);
                        epoll_state.dns_cache.insert(URL.host, ipv4->sin_addr.s_addr);
                    }
                    break;
                }
            }
        }
    }

    if (!connected) {
        // DNS failed or connect failed -> auto reject all links in this domain
        SPDLOG_DEBUG("[EpollCrawler] Failed to connect for robots host={}", URL.host.data());
        invalidateRobots(URL.host);
        return;
    }

    Self::string request = buildGetRobotsHTTPReq(URL);
    auto *entry = connections.emplace(fd, true, std::move(discovered_link), std::move(URL),
                                      redirect_count, std::move(socket_wrapper),
                                      NetworkStates::Connecting, std::move(request));
    if (!entry) {
        SPDLOG_ERROR("[EpollCrawler] failed to emplace robots fd={}", fd);
        invalidateRobots(URL.host);
        return;
    }
    add(fd, EPOLLOUT, DefaultFdType::Default);
}

void EpollCrawler::invalidateRobots(const Self::string_view &host) {
    {
        Self::LockGuard guard(epoll_state.robots_cache.mutex);
        auto entry = epoll_state.robots_cache.find(host);
        if (entry == nullptr) [[unlikely]] {
            epoll_state.robots_cache.insert(
                RobotsCache::Entry{host, 0, Self::UniquePtr<RobotsTxt>(), false, true});
        } else {
            auto to_del = std::move(entry->pending_robots);
            entry->reject_all = true;
        }
    }
}

void EpollCrawler::pushResult(EPollCrawlResult &&result) {
    // pick smallest queue
    int target = pickSmallestResultQueue();

    auto &q = shared_state.result_queues.queues[target];
    Self::LockGuard guard(q.mutex);
    if (q.results.size() >= max_result_queue_size) {
        static thread_local size_t result_queue_full_push_count = 0;
        result_queue_full_push_count++;
        if (result_queue_full_push_count % 1000 == 0) {
            result_queue_full_push_count = 0;
            SPDLOG_WARN(
                "[EpollCrawler][tid={}] result queue full (pushResult) for worker={} url={}", tid,
                target, result.link.link.cstr());
        }
        guard.unlock();
        pending_results.push(std::move(result));
        return;
    }
    q.results.push(std::move(result));
    q.approx_size.fetch_add(1, std::memory_order_relaxed);
    q.cv.signal();
}

int EpollCrawler::pickSmallestResultQueue() {
    size_t min_size =
        shared_state.result_queues.queues[0].approx_size.load(std::memory_order_relaxed);
    int target = 0;
    for (int i = 1; i < num_worker_threads; ++i) {
        size_t s = shared_state.result_queues.queues[i].approx_size.load(std::memory_order_relaxed);
        if (s < min_size) {
            min_size = s;
            target = i;
        }
    }
    return target;
}