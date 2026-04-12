
#include "IPC.h"
#include "epoll.h"
#include "frontier_store.h"
#include "hashset.h"
#include "smart_ptr.h"
#include "spdlog/spdlog.h"
#include "types.h"
#include <arpa/inet.h>
#include <cstdint>
#include <netinet/in.h>
#include <sys/epoll.h>

IPCWorker::IPCWorker(int machine_id, const Self::vector<PeerInfo> &peers, SelectionQueues &queues,
                     FrontierStore &store)
    : EpollLoop<DefaultFdType>(peers.size()), machine_id(machine_id),
      estimated_connections(peers.size() *
                            (peers[0].port_range.second - peers[0].port_range.first)),
      listen_fds([](const int a, const int b) { return a == b; },
                 [](const int k) { return static_cast<uint64_t>(k); },
                 (peers[machine_id].port_range.second - peers[machine_id].port_range.first) * 2),
      peer_connections(), inbound_connections([](const int a, const int b) { return a == b; },
                                              [](const int k) { return static_cast<uint64_t>(k); },
                                              estimated_connections * 1.5),
      outbound_connections([](const int a, const int b) { return a == b; },
                           [](const int k) { return static_cast<uint64_t>(k); },
                           estimated_connections * 1.5),
      selection_queues(queues), frontier_store(store) {

    // listen on our own range of ports
    const auto &my_ports = peers[machine_id].port_range;
    int port_start = my_ports.first;
    int port_end = my_ports.second;
    for (int port = port_start; port < port_end; ++port) {
        int lfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (lfd < 0) {
            throw std::runtime_error("IPCWorker: socket failed");
        }
        int opt = 1;
        setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        fcntl(lfd, F_SETFL, O_NONBLOCK);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY; // addr.sin_addr.s_addr = peers[machine_id].ip;
        addr.sin_port = htons(port);
        SPDLOG_DEBUG("[IPCWorker] listening on port: {}", port);
        if (::bind(lfd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
            throw std::runtime_error("IPCWorker: bind failed");
        }
        if (::listen(lfd, 128) < 0) {
            throw std::runtime_error("IPCWorker: listen failed");
        }
        add(lfd, EPOLLIN, DefaultFdType::Default);
        listen_fds.insert(lfd);
    }

    // init peer connections
    peer_connections.reserve(peers.size());
    for (int i = 0; i < peers.size(); ++i) {
        PeerConnection peer_conn{
            .ip = peers[i].ip,
            .retry_ports = Self::HashSet<uint16_t>(
                [](const uint16_t a, const uint16_t b) { return a == b; },
                [](const uint16_t k) { return static_cast<uint64_t>(std::hash<uint16_t>{}(k)); },
                (port_end - port_start) * 1.5),
            .idle_fds = Self::HashSet<int>([](const int a, const int b) { return a == b; },
                                           [](const int k) { return static_cast<uint64_t>(k); },
                                           (port_end - port_start) * 1.5),
            .next_retry = std::chrono::steady_clock::time_point{},
            .backoff_ms = PeerConnection::initial_backoff_ms,
        };
        if (i != machine_id) {
            int port_start = peers[i].port_range.first;
            int port_end = peers[i].port_range.second;
            // fill retry_ports with all ports in the range
            for (int port = port_start; port < port_end; ++port) {
                peer_conn.retry_ports.insert(static_cast<uint16_t>(port));
            }
        }
        peer_connections.pushBack(std::move(peer_conn));
    }
}

IPCWorker::~IPCWorker() { shutdownAll(); }

void IPCWorker::run() {
    EpollLoop::run();
    SPDLOG_INFO("[IPCWorker] terminating connections");
    shutdownAll();
    SPDLOG_INFO("[IPCWorker] stopped all connections, exiting");
}

void IPCWorker::stop() {
    SPDLOG_INFO("[IPCWorker] stop requested");
    EpollLoop::stop();
    EpollLoop::wake();
}

void IPCWorker::onReadable(int fd) {
    if (listen_fds.contains(fd)) {
        // incoming connection on any listen fd
        sockaddr_in peer_addr{};
        socklen_t peer_len = sizeof(peer_addr);
        int connection_fd = accept(fd, reinterpret_cast<sockaddr *>(&peer_addr), &peer_len);
        if (connection_fd < 0) {
            SPDLOG_WARN("[IPCWorker] accept failed: {}", strerror(errno));
            return;
        }
        // check if it's a known peer by IP, probably ok since only 6 checks
        for (int i = 0; i < peer_connections.size(); ++i) {
            if (i == machine_id) {
                continue;
            }
            if (peer_connections[i].ip == peer_addr.sin_addr.s_addr) {
                auto flags = fcntl(connection_fd, F_GETFL, 0);
                fcntl(connection_fd, F_SETFL, flags | O_NONBLOCK);
                add(connection_fd, EPOLLIN | EPOLLRDHUP, DefaultFdType::Default);
                SPDLOG_INFO("[IPCWorker] accepted connection from peer {}, {}:{}", i,
                            inet_ntoa(peer_addr.sin_addr), ntohs(peer_addr.sin_port));
                // add to our connection
                inbound_connections[connection_fd] =
                    InboundConnection{connection_fd, ReadState::ReadingSize, 0, 0};
                return;
            }
        }

        SPDLOG_WARN("[IPCWorker] rejected connection from unknown peer {}",
                    inet_ntoa(peer_addr.sin_addr));
        ::close(connection_fd);
        return;
    } else {
        // incoming reading
        readIncomingLinks(fd);
    }
}

void IPCWorker::onWritable(int fd) {
    auto *conn = outbound_connections.Find(fd);
    if (!conn) {
        onError(fd);
        return;
    }
    auto &connection = conn->value;
    if (connection->conn_state == ConnectionState::Connecting) {
        if (!finishConnect(fd)) {
            return;
        }
        connection->conn_state = ConnectionState::Connected;
        if (connection->send_state == SendState::Idle) {
            mod(fd, EPOLLRDHUP);
            peer_connections[conn->value->peer_num].idle_fds.insert(fd);
            return;
        }
        // ready to write if has been armed
    }

    while (true) {
        switch (connection->send_state) {
        case SendState::Idle:
            resetOutboundConnection(connection); // done, give back for re-arm
            return;
        case SendState::SendingSize: {
            int n = send(fd, &connection->data_size, sizeof(uint8_t), MSG_NOSIGNAL);
            if (n < 0) {
                if (errno == EAGAIN) {
                    return;
                }
                if (errno != 0) {
                    onError(fd);
                }
                return;
            } else if (n == 0) {
                // Peer closed connection cleanly
                SPDLOG_INFO("[IPCWorker] peer closed connection for send fd={}", fd);
                drop(fd);
                return;
            }
            assert(n == 1);
            connection->bytes_sent = 0;
            connection->send_state = SendState::SendingData;
            break;
        }
        case SendState::SendingData: {
            int n = send(fd, connection->buffer + connection->bytes_sent,
                         connection->data_size - connection->bytes_sent, MSG_NOSIGNAL);
            if (n < 0) {
                if (errno == EAGAIN) {
                    return;
                }
                if (errno != 0) {
                    SPDLOG_WARN("[IPCWorker] send error fd={}: {}", fd, strerror(errno));
                    onError(fd);
                }
                return;
            } else if (n == 0) {
                SPDLOG_INFO("[IPCWorker] peer closed connection for send fd={}", fd);
                drop(fd);
                return;
            }
            connection->bytes_sent += n;
            if (connection->bytes_sent == connection->data_size) {
                if (!rearmOutboundConnection(connection)) {
                    // ntg to serialize
                    resetOutboundConnection(connection);
                    return;
                }
            }
            break;
        }
        }
    }
}

void IPCWorker::onError(int fd) {
    int so_error = 0;
    socklen_t len = sizeof(so_error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
        SPDLOG_INFO("[IPCWorker] onError fd={} getsockopt failed: {}", fd, strerror(errno));
    } else {
        SPDLOG_INFO("[IPCWorker] onError fd={} so_error={} ({})", fd, so_error, strerror(so_error));
    }
    if (listen_fds.contains(fd)) {
        SPDLOG_ERROR("[IPCWorker] critical fd error fd={}", fd);
        return; // don't close these
    }
    drop(fd);
}

void IPCWorker::onIdle() {
    const auto now = std::chrono::steady_clock::now();

    // try to connect all ports to each peer (with backoff)
    for (int i = 0; i < peer_connections.size(); ++i) {
        auto &peer = peer_connections[i];
        if (peer.retry_ports.size() == 0) {
            continue;
        }
        if (now < peer.next_retry) {
            continue;
        }

        tryConnect(i);

        int jitter = rand() % (peer.backoff_ms / 4 + 1);
        peer.next_retry = now + std::chrono::milliseconds(peer.backoff_ms + jitter);
        peer.backoff_ms = std::min(peer.backoff_ms * 2, PeerConnection::max_backoff_ms);
    }

    // for any connected, we rearm them
    for (int i = 0; i < peer_connections.size(); ++i) {
        if (i == machine_id || selection_queues.remoteBucketSize(i) == 0) {
            continue;
        }
        auto &peer = peer_connections[i];
        Self::vector<int> to_move;
        for (auto it = peer.idle_fds.begin(); it != peer.idle_fds.end(); ++it) {
            to_move.pushBack(*it);
        }
        for (int fd : to_move) {
            auto *entry = outbound_connections.Find(fd);
            if (!entry) {
                continue;
            }
            if (rearmOutboundConnection(entry->value)) {
                peer.idle_fds.erase(fd);
                mod(fd, EPOLLOUT | EPOLLRDHUP);
            }
        }
    }
}

void IPCWorker::drop(int fd) {
    if (listen_fds.contains(fd)) {
        SPDLOG_ERROR("[IPCWorker] Drop called on listen fds -> CRITICAL ERROR, Ignoring");
        return;
    }
    auto *entry = inbound_connections.Find(fd);
    if (entry != nullptr) {
        return dropInbound(fd);
    }
    dropOutbound(fd);
}

void IPCWorker::dropOutbound(int fd) {
    remove(fd);
    ::close(fd);
    auto *entry = outbound_connections.Find(fd);
    if (entry == nullptr) {
        SPDLOG_ERROR("[IPCWorker] Could not find outbound fd={}", fd);
        return;
    }
    int peer = entry->value->peer_num;
    peer_connections[peer].retry_ports.insert(entry->value->port);
    peer_connections[peer].idle_fds.erase(fd);
    outbound_connections.erase(fd);
}

void IPCWorker::dropInbound(int fd) {
    remove(fd);
    ::close(fd);
    inbound_connections.erase(fd);
}

void IPCWorker::tryConnect(int index) {
    auto &peer = peer_connections[index];
    // copy ports to try (avoid iterator invalidation)
    Self::vector<uint16_t> ports_to_try;
    ports_to_try.reserve(peer.retry_ports.size());
    for (const auto &port : peer.retry_ports) {
        ports_to_try.pushBack(port);
    }

    for (uint16_t port : ports_to_try) {
        int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd < 0) {
            SPDLOG_WARN("[IPCWorker] socket() failed for peer {} port {}: {}", index, port,
                        strerror(errno));
            continue;
        }
        fcntl(fd, F_SETFL, O_NONBLOCK);

        // // bind source IP to our own loopback address
        // sockaddr_in local_addr{};
        // local_addr.sin_family = AF_INET;
        // local_addr.sin_addr.s_addr = peer_connections[machine_id].ip;
        // local_addr.sin_port = 0;
        // if (::bind(fd, reinterpret_cast<sockaddr *>(&local_addr), sizeof(local_addr)) < 0) {
        //     SPDLOG_WARN("[IPCWorker] bind source IP failed for peer {}: {}", index,
        //                 strerror(errno));
        //     ::close(fd);
        //     continue;
        // }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = peer.ip;
        addr.sin_port = htons(port);

        int res = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
        if (res == 0) {
            SPDLOG_INFO("[IPCWorker] connected to peer {}:{} (fd={})", index, port, fd);
        }
        if (res == 0 || errno == EINPROGRESS) {
            // success or in progress
            peer.retry_ports.erase(port);
            auto conn = Self::UniquePtr<OutboundConnection>::make(
                fd, ConnectionState::Connecting, SendState::Idle, index, port, 0, 0);
            outbound_connections[fd] = std::move(conn);
            add(fd, EPOLLOUT | EPOLLRDHUP, DefaultFdType::Default);
            SPDLOG_INFO("[IPCWorker] initiated connection to peer {}:{} (fd={})", index, port, fd);
        } else {
            SPDLOG_WARN("[IPCWorker] connect() failed for peer {} port {}: {}", index, port,
                        strerror(errno));
            ::close(fd);
        }
    }
}

void IPCWorker::readIncomingLinks(int fd) {
    auto *entry = inbound_connections.Find(fd);
    if (!entry) {
        SPDLOG_WARN("[IPCWorker] unknown inbound fd={}", fd);
        onError(fd);
        return;
    }
    auto &connection = entry->value;
    while (true) {
        switch (connection.read_state) {
        case ReadState::ReadingSize: {
            int n =
                recv(fd, reinterpret_cast<char *>(&connection.current_size) + connection.bytes_read,
                     sizeof(uint8_t) - connection.bytes_read, 0);
            if (n < 0) {
                if (errno == EAGAIN) {
                    return;
                }
                if (errno != 0) {
                    SPDLOG_WARN("[IPCWorker] recv error fd={}: {}", fd, strerror(errno));
                    onError(fd);
                }
                return;
            } else if (n == 0) {
                SPDLOG_INFO("[IPCWorker] peer closed connection for read fd={}", fd);
                drop(fd);
                return;
            }
            assert(n == 1);
            SPDLOG_DEBUG("[IPCWorker] read size {} from fd={}", connection.current_size, fd);
            if (connection.current_size == 0) {
                SPDLOG_ERROR("[IPCWorker] invalid frame size {} on fd={}", connection.current_size,
                             fd);
                onError(fd);
                return;
            }
            connection.bytes_read = 0;
            connection.read_state = ReadState::ReadingData;

            break;
        }
        case ReadState::ReadingData: {
            int n = recv(fd, connection.buffer + connection.bytes_read,
                         connection.current_size - connection.bytes_read, 0);
            if (n <= 0) {
                if (errno == EAGAIN) {
                    return;
                }
                if (n == 0) {
                    SPDLOG_INFO("[IPCWorker] peer closed connection for read fd={}", fd);
                } else {
                    SPDLOG_WARN("[IPCWorker] recv error fd={}: {}", fd, strerror(errno));
                }
                onError(fd);
                return;
            }
            connection.bytes_read += n;
            if (connection.bytes_read == connection.current_size) {
                auto link = DiscoveredLink::read(connection.buffer,
                                                 connection.buffer + connection.current_size);
                assert(link.link.startsWith("https://"));
                SPDLOG_DEBUG("[IPCWorker] read link [{}] from fd={}", link.link.data(), fd);
                if (link.getLinkTier() != LinkTierList::Discard) {
                    SPDLOG_INFO("[IPCWorker] inserting link [{}] into frontier_store", link.link.data());
                    frontier_store.insert(link);
                }
                connection.bytes_read = 0;
                connection.read_state = ReadState::ReadingSize;
            }
            break;
        }
        }
    }
}

bool IPCWorker::finishConnect(int fd) {
    int so_error = 0;
    socklen_t len = sizeof(so_error);

    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
        SPDLOG_WARN("[IPCWorker] getsockopt(SO_ERROR) failed fd={}: {}", fd, strerror(errno));
        drop(fd);
        return false;
    }

    if (so_error != 0) {
        SPDLOG_WARN("[IPCWorker] connect failed for fd={}: {}", fd, strerror(so_error));
        drop(fd);
        return false;
    }
    auto *entry = outbound_connections.Find(fd);
    if (entry) {
        int peer_idx = entry->value->peer_num;
        uint16_t port = entry->value->port;
        SPDLOG_INFO("[IPCWorker] finishConnect: connected to peer {}:{} (fd={})", peer_idx, port, fd);
        peer_connections[peer_idx].backoff_ms = PeerConnection::initial_backoff_ms;
        peer_connections[peer_idx].next_retry = std::chrono::steady_clock::time_point{};
    }
    return true;
}

void IPCWorker::shutdownAll() {
    // close all listening fds
    for (auto it = listen_fds.begin(); it != listen_fds.end(); ++it) {
        int lfd = *it;
        remove(lfd);
        ::close(lfd);
    }
    listen_fds.clear();

    // close all inbound connections
    for (auto it = inbound_connections.begin(); it != inbound_connections.end(); ++it) {
        int fd = it->key;
        shutdown(fd, SHUT_RDWR);
        remove(fd);
        ::close(fd);
    }
    inbound_connections.clear();

    // close all outbound connections and reset peers
    for (int i = 0; i < peer_connections.size(); ++i) {
        if (i == machine_id) {
            continue;
        }
        auto &peer = peer_connections[i];

        for (auto it = outbound_connections.begin(); it != outbound_connections.end(); ++it) {
            if (it->value->peer_num == i) {
                int fd = it->key;
                shutdown(fd, SHUT_RDWR);
                remove(fd);
                ::close(fd);
            }
        }
    }
    outbound_connections.clear();
}

void IPCWorker::resetOutboundConnection(Self::UniquePtr<OutboundConnection> &connection) {
    connection->send_state = SendState::Idle;
    connection->data_size = 0;
    connection->bytes_sent = 0;
    const int fd = connection->fd;
    mod(fd, EPOLLRDHUP);
    peer_connections[connection->peer_num].idle_fds.insert(fd);
}

bool IPCWorker::rearmOutboundConnection(Self::UniquePtr<OutboundConnection> &connection) {
    int peer_index = connection->peer_num;
    connection->data_size = selection_queues.serializeOneRemoteLink(
        peer_index, connection->buffer, connection->buffer + sizeof(connection->buffer));
    if (connection->data_size == 0) {
        // no more data to send
        return false;
    }
    connection->send_state = SendState::SendingSize;
    connection->bytes_sent = 0;
    return true;
}