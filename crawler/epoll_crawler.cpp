#include "epoll_crawler.h"
#include "Common.h"
#include "LinuxGet.h"
#include "Robots.h"
#include "StringLib.h"
#include "circular_buffer.h"
#include "config.h"
#include "epoll.h"
#include "lock.h"
#include "smart_ptr.h"
#include "types.h"
#include <atomic>
#include <cerrno>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <sys/epoll.h>

EpollCrawler::EpollCrawler(SelectionQueues &q, EPollCrawlResultQueues &res_q,
                           SharedEpollState &state, int refill_fd, int shutdown_fd,
                           int max_inflight)
    : EpollLoop(max_inflight), selection_queues(q), result_queues(res_q), shared(state),
      refill_requested(false), wait_trigger(-1), max_inflight(max_inflight), refill_fd(refill_fd),
      shutdown_fd(shutdown_fd),
      connections([](const int a, const int b) { return a == b; },
                  [](const int key) { return static_cast<uint64_t>(std::hash<int>{}(key)); },
                  max_inflight * 2),
      ban_list([](const Self::string_view &a, const Self::string_view &b) { return a == b; },
               [](const Self::string_view &key) { return strHash(key); },
               num_file_extensions * 1.5) {
    for (const auto &ext :
         {".3g2",  ".3gp", ".7z",   ".aac",  ".abw",  ".arc",  ".avi",  ".azw",   ".bin",   ".bz",
          ".bz2",  ".csh", ".css",  ".csv",  ".doc",  ".docx", ".eot",  ".epub",  ".gif",   ".ico",
          ".ics",  ".jar", ".jpeg", ".jpg",  ".js",   ".json", ".mid",  ".midi",  ".mpeg",  ".mpkg",
          ".odp",  ".ods", ".odt",  ".oga",  ".ogv",  ".ogx",  ".otf",  ".pdf",   ".png",   ".ppt",
          ".pptx", ".rar", ".rtf",  ".sh",   ".svg",  ".swf",  ".tar",  ".tif",   ".tiff",  ".ts",
          ".ttf",  ".vsd", ".wav",  ".weba", ".webm", ".webp", ".woff", ".woff2", ".xhtml", ".xls",
          ".xlsx", ".xml", ".xul",  ".zip"}) {
        ban_list[ext] = true;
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
    SPDLOG_INFO("[EpollCrawler] stop requested");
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

void EpollCrawler::onIdle() { spawnPending(); }

void EpollCrawler::drop(int fd) {
    SPDLOG_DEBUG("[EpollCrawler] dropping fd={}", fd);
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
                if (ban_list.Find(resource_ext) != nullptr) {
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
        SPDLOG_DEBUG("[EpollCrawler] skip discard tier link [{}]", discovered_link.link.cstr());
        return;
    }
    if (discovered_link.data.dist_from_seed > max_seed_dist_depth) {
        SPDLOG_DEBUG("[EpollCrawler] skip link over max depth: depth={}",
                     static_cast<int>(discovered_link.data.dist_from_seed));
        return;
    }
    bool is_ssl = discovered_link.link[4] == 's';
    ParsedUrl URL(discovered_link.link);
    if (!URL.valid || isBanned(URL)) {
        SPDLOG_DEBUG("[EpollCrawler] skip invalid url or banned resource: [{}]",
                     discovered_link.link.cstr());
        return;
    }

    {
        Self::LockGuard robot_guard(shared.robots_cache.mutex);
        auto *entry = shared.robots_cache.find(URL.host);
        if (entry == nullptr) {
            shared.robots_cache.markPending(URL.host);
            robot_guard.unlock();
            // no robots, make one
            {
                Self::LockGuard guard(shared.mutex);
                shared.pending_robots[URL.host].push(discovered_link);
            }
            createRobotsRequest(std::move(URL), std::move(discovered_link), is_ssl, redirect_count);
            return;
        }
        if (entry->isPending()) {
            Self::LockGuard guard(shared.mutex);
            shared.pending_robots[URL.host].push(std::move(discovered_link));
            return;
        }
        if (entry->reject_all) {
            SPDLOG_DEBUG("[EpollCrawler] robots reject_all url={}", discovered_link.link.cstr());
            return;
        }
        if (!entry->isAllowed(URL.path)) {
            SPDLOG_DEBUG("[EpollCrawler] robots disallowed url={}", discovered_link.link.cstr());
            return;
        }
    }

    auto cache_key = makeConnectionCacheKey(is_ssl, URL.host, URL.port);
    ConnectionCache::Entry pooled_entry;
    if (shared.connection_cache.take(cache_key, pooled_entry) && pooled_entry.socket) {
        int fd = pooled_entry.socket->fd;
        Self::string request = buildGetHTTPReq(URL);

        auto *inflight_entry = connections.emplace(
            fd, false, std::move(discovered_link), std::move(URL), redirect_count,
            std::move(pooled_entry.socket), NetworkStates::Sending, std::move(request));
        if (inflight_entry == nullptr) {
            SPDLOG_ERROR("[EpollCrawler] failed to emplace reused fd={} connections.size={}", fd,
                         connections.size());
            return;
        }
        add(fd, EPOLLOUT, DefaultFdType::Default);
        SPDLOG_DEBUG("[EpollCrawler] connection reused: [{}]",
                     inflight_entry->value.link.link.data());
        return;
    }

    Self::UniquePtr<SocketWrapper> socket_wrapper(new SocketWrapper(is_ssl));
    int fd = socket_wrapper->fd;

    bool connected = false;
    auto cached = shared.dns_cache.find(URL.host);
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
            SPDLOG_DEBUG("[EpollCrawler] DNS resolve failed host={} port={} status={}",
                         URL.host.data(), URL.port.data(), addr_info.status);
            return;
        }

        for (addrinfo *curr = addr_info.head_addr; curr != nullptr; curr = curr->ai_next) {
            int ret = ::connect(fd, curr->ai_addr, curr->ai_addrlen);
            if (ret == 0 || errno == EINPROGRESS) {
                connected = true;
                auto *ipv4 = reinterpret_cast<sockaddr_in *>(curr->ai_addr);
                shared.dns_cache.insert(URL.host, ipv4->sin_addr.s_addr);
                break;
            }
            SPDLOG_WARN("[EpollCrawler] connect failed for {}: {}", URL.host.data(),
                        strerror(errno));
        }
    }

    if (!connected) {
        SPDLOG_DEBUG("[EpollCrawler] unable to connect host={} port={}", URL.host.data(),
                     URL.port.data());
        return;
    }

    Self::string request = buildGetHTTPReq(URL);

    SPDLOG_DEBUG("[EpollCrawler] queued request fd={} host={} path={}", fd, URL.host.data(),
                 URL.path.empty() ? "None" : URL.path.data());

    auto *entry = connections.emplace(fd, false, std::move(discovered_link), std::move(URL),
                                      redirect_count, std::move(socket_wrapper),
                                      NetworkStates::Connecting, std::move(request));
    if (entry == nullptr) {
        SPDLOG_ERROR("[EpollCrawler] failed to emplace fd={} connections.size={}", fd,
                     connections.size());
        return;
    }
    SPDLOG_DEBUG("[EpollCrawler] emplaced fd={} connections.size={}", fd, connections.size());
    add(fd, EPOLLOUT, DefaultFdType::Default);
}

void EpollCrawler::handshake(int fd, InFlightRequest &req) {
    req.state = NetworkStates::SSLHandshake;
    int rc = SSL_connect(req.socket_wrapper->ssl);
    if (rc == 1) {
        SPDLOG_DEBUG("[EpollCrawler] ssl handshake complete fd={}", fd);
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
        SPDLOG_DEBUG("[EpollCrawler] ssl handshake failed fd={} err={}", fd,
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
                SPDLOG_WARN("[crawler] dropping connection [{}]: MAX_BYTES_ALLOWED exceeded",
                            Self::string(req.url.host + '/' + req.url.path).cstr());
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
                        SPDLOG_DEBUG("[EpollCrawler] parsed header boundary fd={} header_size={}",
                                     fd, req.response_header.size());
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
                // no more data for now or retry errors
                return;
            }
            // otherwise we drop and ignore
            SPDLOG_WARN("[crawler] dropping connection [{}]: SSL error",
                        Self::string(req.url.host + '/' + req.url.path).cstr());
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
        SPDLOG_DEBUG("[EpollCrawler] invalid header fd={}", fd);
        drop(fd);
        return;
    }

    if (req.is_robot) {
        if (req.parsed_header->status_code == HttpResponseCode::NOT_FOUND ||
            req.parsed_header->status_code == HttpResponseCode::GONE) {
            {
                Self::LockGuard guard(shared.robots_cache.mutex);
                shared.robots_cache.markAllowed(req.url.host);
            }
            drainPendingRobots(req.url.host);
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
                SPDLOG_DEBUG("[EpollCrawler] robots redirect fd={} -> {}", fd, link.link.cstr());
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
            SPDLOG_DEBUG("[EpollCrawler] robots non-200 host={}", req.url.host.data());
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
                SPDLOG_DEBUG("[EpollCrawler] redirect fd={} -> {}, tier={}", fd, link.link.cstr(),
                             toString(link.getLinkTier()).cstr());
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
            SPDLOG_DEBUG("Crawler has been rate limited on link: {}", req.link.link.cstr());
            [[fallthrough]];
        default:
            drop(fd);
            return;
        }

        if (req.parsed_header->content_type == ContentType::Unknown) {
            SPDLOG_DEBUG("[EpollCrawler] non-html/xml content dropped fd={}", fd);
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

    // transfer-encoding takes priority over content-length
    if (!parsed_header.transfer_encoding.empty()) {
        if (parsed_header.transfer_encoding == "chunked") {
            while (true) {
                int n = req.socket_wrapper->recv_wrapper(buf, sizeof(buf));
                if (n > 0) {
                    req.response_body.append(buf, n);
                    if (req.response_body.size() > InFlightRequest::MAX_BYTES_ALLOWED) {
                        drop(fd);
                        return;
                    }
                    size_t size = req.response_body.size();
                    if (size >= 5 && req.response_body[size - 5] == '0' &&
                        req.response_body[size - 4] == '\r' &&
                        req.response_body[size - 3] == '\n' &&
                        req.response_body[size - 2] == '\r' &&
                        req.response_body[size - 1] == '\n') {
                        SPDLOG_DEBUG("[EpollCrawler] chunked body complete fd={} bytes={}", fd,
                                     req.response_body.size());
                        queueResults(fd, req, EncodingType::Chunked);
                        return;
                    }
                } else {
                    int err = req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n)
                                                         : errno;
                    if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                        return;
                    }
                    drop(fd);
                    return;
                }
            }

        } else if (parsed_header.transfer_encoding == "gzip") {
            while (true) {
                int n = req.socket_wrapper->recv_wrapper(buf, sizeof(buf));
                if (n > 0) {
                    req.response_body.append(buf, n);
                    if (req.response_body.size() > InFlightRequest::MAX_BYTES_ALLOWED) {
                        drop(fd);
                        return;
                    }
                } else if (n == 0) {
                    SPDLOG_DEBUG("[EpollCrawler] gzip body complete fd={} bytes={}", fd,
                                 req.response_body.size());
                    queueResults(fd, req, EncodingType::Gzip);
                    return;
                } else {
                    int err = req.socket_wrapper->is_ssl ? SSL_get_error(req.socket_wrapper->ssl, n)
                                                         : errno;
                    if (err == EAGAIN || err == SSL_ERROR_WANT_READ) {
                        return;
                    }
                    drop(fd);
                    return;
                }
            }

        } else {
            drop(fd);
            return;
        }
    }

    // content-length path
    if (parsed_header.content_length > 0) {
        auto content_length = parsed_header.content_length;
        if (content_length >= InFlightRequest::MAX_BYTES_ALLOWED) {
            drop(fd);
            return;
        }

        // may have overflow bytes from header
        int bytes_recv = req.bytes > 0 ? req.bytes : req.response_body.size();
        req.response_body.resize(content_length);
        if (bytes_recv >= content_length) {
            SPDLOG_DEBUG("[EpollCrawler] content-length body already complete fd={} bytes={}", fd,
                         content_length);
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
                drop(fd);
                return;
            }
        }
        SPDLOG_DEBUG("[EpollCrawler] content-length body complete fd={} bytes={}", fd,
                     content_length);
        queueResults(fd, req, EncodingType::None);
        return;
    }

    // no content-length or transfer-encoding
    drop(fd);
}

void EpollCrawler::connect(int fd, InFlightRequest &req) {
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) {
        SPDLOG_WARN("[EpollCrawler] connect failed for {}: {}", req.url.host.data(), strerror(err));
        drop(fd);
        return;
    }

    if (req.socket_wrapper->is_ssl) {
        SSL_set_tlsext_host_name(req.socket_wrapper->ssl, req.url.host.data());
        SPDLOG_DEBUG("[EpollCrawler] connected fd={} host={} (ssl)", fd, req.url.host.data());
        req.state = NetworkStates::SSLHandshake;
        mod(fd, EPOLLOUT);
    } else {
        SPDLOG_DEBUG("[EpollCrawler] connected fd={} host={} (plain)", fd, req.url.host.data());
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
    SPDLOG_DEBUG("[EpollCrawler] request sent fd={} bytes={}", fd, len);
    req.bytes = 0;
    req.state = NetworkStates::ReadingHeader;
    mod(fd, EPOLLIN);
}

void EpollCrawler::queueResults(int fd, InFlightRequest &req, EncodingType enc_type) {
    if (req.is_robot) {
        if (enc_type == EncodingType::Chunked && !chunkedDecode(req.response_body)) {
            SPDLOG_WARN("[EpollCrawler] failed to decode chunked robots fd={}", fd);
            invalidateRobots(req.url.host);
            drop(fd);
            return;
        }
        SPDLOG_INFO("[EpollCrawler] robots.txt fetched fd={} host={} bytes={}", fd,
                    req.url.host.data(), req.response_body.size());
        auto robots = Self::UniquePtr<RobotsTxt>(new RobotsTxt(
            reinterpret_cast<const Utf8 *>(req.response_body.data()), req.response_body.size()));
        for (const auto &sm : robots->sitemap) {
            selection_queues.insert(DiscoveredLink{{0}, sm});
            SPDLOG_DEBUG("[EpollCrawler] sitemap queued on selection: {}", sm.cstr());
        }
        {
            Self::LockGuard guard(shared.robots_cache.mutex);
            shared.robots_cache.markFetched(req.url.host, std::move(robots));
        }
        drainPendingRobots(req.url.host);
        SPDLOG_DEBUG("[EpollCrawler] drained pending robots for host={}", req.url.host.data());
    } else {
        const auto index = strHash(req.link.link) % num_worker_threads;
        auto &q = result_queues.queues[index];
        Self::LockGuard guard(q.mutex);
        SPDLOG_DEBUG("[EpollCrawler] queue result fd={} type={} body_bytes={}", fd,
                     static_cast<int>(enc_type), req.response_body.size());

        q.results.push(EPollCrawlResult{enc_type, req.parsed_header->content_type,
                                        std::move(req.link), std::move(req.response_body)});
        q.cv.signal();
    }

    if (req.parsed_header.has_value() && req.parsed_header->connection_close) {
        SPDLOG_INFO("[EpollCrawler] connection closed [{}]", req.url.host.data());
        drop(fd);
        return;
    }
    SPDLOG_INFO("[EpollCrawler] connection kept-alive [{}]", req.url.host.data());

    auto origin_key =
        makeConnectionCacheKey(req.socket_wrapper->is_ssl, req.url.host, req.url.port);
    shared.connection_cache.insert(origin_key, std::move(req.socket_wrapper));
    remove(fd);
    connections.erase(fd);
}

void EpollCrawler::spawnPending() {
    // pull from selection queue and create InFlightRequests
    // may need to request from main to refill
    for (size_t i = connections.size(); i < static_cast<size_t>(max_inflight); ++i) {
        auto next = selection_queues.getNext();
        if (!next.has_value()) {
            if (!refill_requested.load(std::memory_order_acquire)) {
                SPDLOG_DEBUG("[EpollCrawler] selection queues empty, requesting refill");
                uint64_t val = 1;
                write(refill_fd, &val, sizeof(val));
                refill_requested.store(true, std::memory_order_release);
            }
            break;
        }
        createInFlightRequest(std::move(next.value()), 0);
    }
}

void EpollCrawler::refillDone() { refill_requested.store(false, std::memory_order_release); }

void EpollCrawler::run() {
    EpollLoop::run();
    SPDLOG_INFO("[EpollCrawler] dropping {} remaining connections", connections.size());
    for (auto it = connections.begin(); it != connections.end(); ++it) {
        remove(it->key); // NOTE: can't use drop since that erases from connections too
    }
    connections.clear();
    SPDLOG_INFO("[EpollCrawler] dropped remaining connections, exiting");
}

void EpollCrawler::createRobotsRequest(ParsedUrl &&URL, DiscoveredLink &&discovered_link,
                                       bool is_ssl, int redirect_count) {

    uint32_t cached_ip = shared.dns_cache.find(URL.host);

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
                    shared.dns_cache.insert(URL.host, ipv4->sin_addr.s_addr);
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
        Self::LockGuard guard(shared.robots_cache.mutex);
        shared.robots_cache.markDenied(host);
    }
    {
        Self::LockGuard guard(shared.mutex);
        shared.pending_robots.erase(host);
    }
}

void EpollCrawler::drainPendingRobots(const Self::string_view &host) {
    CircularBuffer<DiscoveredLink> to_requeue;
    {
        Self::LockGuard guard(shared.mutex);
        auto *pending = shared.pending_robots.Find(host);
        if (!pending) {
            return;
        }
        to_requeue = std::move(pending->value);
        shared.pending_robots.erase(host);
    }
    while (to_requeue.size() > 0) {
        selection_queues.insert(to_requeue.pull());
    }
}