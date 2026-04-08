#include "IPC.h"
#include "LinuxGet.h"
#include "epoll.h"
#include "frontier_store.h"
#include "types.h"
#include <arpa/inet.h>
#include <netinet/in.h>

void PeerConnection::reset() {
    if (fd != -1) {
        ::close(fd);
    }
    fd = -1;
    state = PeerState::Disconnected;
    resetSend();
}

void PeerConnection::resetSend() {
    send_state = SendState::Idle;
    num_links_left = 0;
    size = 0;
    bytes = 0;
}

IPCWorker::IPCWorker(int machine_id, Self::vector<PeerInfo> &&peers, SelectionQueues &queues,
                     FrontierStore &store)
    : EpollLoop<DefaultFdType>(peers.size()), machine_id(machine_id), send_trigger_fd(-1),
      listen_fd(-1), peer_infos(std::move(peers)), peer_connections(),
      fd_to_peers([](const int a, const int b) { return a == b; },
                  [](const int k) { return static_cast<uint64_t>(std::hash<int>{}(k)); },
                  peer_infos.size() * 2),
      inbound_connections([](const int a, const int b) { return a == b; },
                          [](const int k) { return static_cast<uint64_t>(std::hash<int>{}(k)); },
                          peer_infos.size() * 2),
      selection_queues(queues), frontier_store(store) {
    // send trigger eventfd
    send_trigger_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (send_trigger_fd < 0) {
        throw std::runtime_error("IPCWorker: eventfd failed");
    }
    add(send_trigger_fd, EPOLLIN, DefaultFdType::Default);

    // listen on our own port
    int lfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (lfd < 0) {
        throw std::runtime_error("IPCWorker: socket failed");
    }

    int opt = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    fcntl(lfd, F_SETFL, O_NONBLOCK);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    SPDLOG_DEBUG("[IPCWorker] listening on port: {}", peer_infos[machine_id].port.data());
    addr.sin_port = htons(std::stoi(peer_infos[machine_id].port.data()));

    if (bind(lfd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
        throw std::runtime_error("IPCWorker: bind failed");
    }
    if (::listen(lfd, 128) < 0) {
        throw std::runtime_error("IPCWorker: listen failed");
    }

    add(lfd, EPOLLIN, DefaultFdType::Default);
    listen_fd = lfd;

    // init peer ips
    for (int i = 0; i < (int)peer_infos.size(); ++i) {
        if (i == machine_id) {
            peer_infos[i].ip = 0;
            continue;
        }
        AddrInfoWrapper addr_info(peer_infos[i].host.data(), peer_infos[i].port.data());
        if (addr_info.status != 0 || !addr_info.head_addr) {
            peer_infos[i].ip = 0;
            continue;
        }
        auto *ipv4 = reinterpret_cast<sockaddr_in *>(addr_info.head_addr->ai_addr);
        peer_infos[i].ip = ipv4->sin_addr.s_addr;
    }

    // init peers and attempt to connect (non-blockingly)
    peer_connections.reserve(peer_infos.size());
    for (int i = 0; i < peer_infos.size(); ++i) {
        if (i == machine_id) {
            peer_connections.emplaceBack(listen_fd, 0, 0, 0, PeerState::Self, SendState::Idle);
            continue;
        }
        peer_connections.emplaceBack(-1, 0, 0, 0, PeerState::Self, SendState::Idle);
        tryConnect(i);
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

void IPCWorker::triggerSend() {
    SPDLOG_INFO("[IPCWorker] triggered send");
    uint64_t val = 1;
    write(send_trigger_fd, &val, sizeof(val));
}

void IPCWorker::onReadable(int fd) {
    if (fd == send_trigger_fd) {
        clearSendTrigger();
        for (int i = 0; i < peer_connections.size(); ++i) {
            if (i == machine_id) {
                continue;
            }
            auto &peer = peer_connections[i];
            switch (peer.state) {
            case PeerState::Disconnected:
                if (!tryConnect(i)) {
                    assert(peer.fd == -1);
                    continue;
                }
                // if success, we must be in either connecting or connected
                [[fallthrough]];
            case PeerState::Connecting:
                [[fallthrough]];
            case PeerState::Connected:
                assert(peer.fd != -1);
                if (peer.send_state == SendState::Idle) {
                    // trigger sending if possible
                    peer.bytes = 0;
                    peer.num_links_left = selection_queues.remoteBucketSize(i);
                    if (peer.num_links_left == 0) {
                        continue;
                    }
                    peer.send_state = SendState::SendingSize;
                    pullNextLink(i);
                    mod(peer.fd, EPOLLOUT | EPOLLRDHUP);
                } else {
                    // not idle means we still have pending messages
                    assert(peer.num_links_left > 0);
                    // update with + 1 for the current pending message
                    peer.num_links_left = selection_queues.remoteBucketSize(i) + 1;
                }
                break;
            case PeerState::Self:
                assert(false); // should not be in this case
                break;
            }
        }
        return;
    } else if (fd == listen_fd) {
        // incoming connection
        sockaddr_in peer_addr{};
        socklen_t peer_len = sizeof(peer_addr);
        int connection_fd = accept(listen_fd, reinterpret_cast<sockaddr *>(&peer_addr), &peer_len);
        if (connection_fd < 0) {
            SPDLOG_WARN("[IPCWorker] accept failed: {}", strerror(errno));
            return;
        }
        // check if its a known peer
        bool found = false;
        for (int i = 0; i < (int)peer_infos.size(); ++i) {
            if (i == machine_id) {
                continue;
            }
            if (peer_infos[i].ip == peer_addr.sin_addr.s_addr) {
                found = true;
                break;
            } else if (peer_infos[i].ip == 0) {
                // no ip cached, we try again
                AddrInfoWrapper addr_info(peer_infos[i].host.data(), peer_infos[i].port.data());
                if (addr_info.status != 0 || !addr_info.head_addr) {
                    continue;
                }
                auto *ipv4 = reinterpret_cast<sockaddr_in *>(addr_info.head_addr->ai_addr);
                if (ipv4->sin_addr.s_addr == peer_addr.sin_addr.s_addr) {
                    found = true;
                    peer_infos[i].ip = ipv4->sin_addr.s_addr;
                    break;
                }
            }
        }
        if (!found) {
            SPDLOG_WARN("[IPCWorker] rejected connection from unknown peer {}",
                        inet_ntoa(peer_addr.sin_addr));
            close(connection_fd);
            return;
        }
        auto flags = fcntl(fd, F_GETFL, 0);
        fcntl(connection_fd, F_SETFL, flags | O_NONBLOCK);
        add(connection_fd, EPOLLIN | EPOLLRDHUP, DefaultFdType::Default);
        SPDLOG_INFO("[IPCWorker] accepted connection from {}:{}", inet_ntoa(peer_addr.sin_addr),
                    ntohs(peer_addr.sin_port));
        inbound_connections[connection_fd] = InboundConnection{ReadState::ReadingSize, 0, 0};
    } else {
        // incoming reading
        readIncomingLinks(fd);
    }
}

void IPCWorker::onWritable(int fd) {
    auto *entry = fd_to_peers.Find(fd);
    if (!entry) {
        onError(fd);
        return;
    }
    auto &peer = peer_connections[entry->value];

    if (peer.state == PeerState::Connecting) {
        if (!finishConnect(fd, entry->value)) {
            return;
        }
        if (peer.send_state == SendState::Idle) {
            mod(fd, EPOLLRDHUP);
            return;
        }
        assert(peer.send_state == SendState::SendingSize);
        // ready to write if has been triggered
    }

    while (true) {
        switch (peer.send_state) {
        case SendState::Idle:
            mod(fd, EPOLLRDHUP); // don't keep waking this until trigger
            return;
        case SendState::SendingSize: {
            if (peer.num_links_left == 0 || peer.size == 0) {
                peer.resetSend();
                mod(fd, EPOLLRDHUP);
                return;
            }
            uint16_t network_size = htons(peer.size);
            int n = send(fd, reinterpret_cast<char *>(&network_size) + peer.bytes,
                         sizeof(uint16_t) - peer.bytes, MSG_NOSIGNAL);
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
            peer.bytes += n;
            if (peer.bytes == sizeof(uint16_t)) {
                peer.bytes = 0;
                peer.send_state = SendState::SendingData;
            }
            break;
        }
        case SendState::SendingData: {
            int n = send(fd, peer.buffer + peer.bytes, peer.size - peer.bytes, MSG_NOSIGNAL);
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
            peer.bytes += n;
            if (peer.bytes == peer.size) {
                --peer.num_links_left;
                peer.bytes = 0;
                if (peer.num_links_left > 0) {
                    peer.send_state = SendState::SendingSize;
                    pullNextLink(entry->value);
                } else {
                    peer.send_state = SendState::Idle;
                }
            }
            break;
        }
        }
    }
}

void IPCWorker::onError(int fd) {
    SPDLOG_INFO("[IPCWorker] onError fd={} errno={} ({})", fd, errno, strerror(errno));
    if (fd == listen_fd || fd == send_trigger_fd) {
        SPDLOG_ERROR("[IPCWorker] critical fd error fd={}", fd);
        return; // don't close these
    }
    if (fd_to_peers.Find(fd)) {
        drop(fd);
    } else {
        dropInbound(fd);
    }
}

void IPCWorker::onIdle() {}

void IPCWorker::drop(int fd) {
    auto *entry = fd_to_peers.Find(fd);
    if (entry == nullptr) {
        return;
    }
    remove(fd);
    close(fd);
    peer_connections[entry->value].reset();
    fd_to_peers.erase(fd);
}

void IPCWorker::dropInbound(int fd) {
    remove(fd);
    close(fd);
    inbound_connections.erase(fd);
}

void IPCWorker::resetPeer(int index) {
    auto &peer = peer_connections[index];
    if (peer.fd != -1) {
        remove(peer.fd);
        close(peer.fd);
        fd_to_peers.erase(peer.fd);
    }
    peer.reset();
}

bool IPCWorker::tryConnect(int index) {
    auto &peer = peer_connections[index];
    if (peer.fd != -1) {
        resetPeer(index);
    }

    peer.fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (peer.fd == -1) {
        SPDLOG_WARN("[IPCWorker] socket() failed for peer {}: {}", index, strerror(errno));
        return false;
    }

    int flags = fcntl(peer.fd, F_GETFL, 0);
    fcntl(peer.fd, F_SETFL, flags | O_NONBLOCK);

    const auto &info = peer_infos[index];
    AddrInfoWrapper addr_info(info.host.data(), info.port.data());
    if (addr_info.status != 0 || !addr_info.head_addr) {
        SPDLOG_WARN("[IPCWorker] DNS failed for peer {}: [{}:{}]", index, info.host.data(),
                    info.port.data());
        resetPeer(index);
        return false;
    }

    for (addrinfo *curr = addr_info.head_addr; curr != nullptr; curr = curr->ai_next) {
        int ret = ::connect(peer.fd, curr->ai_addr, curr->ai_addrlen);
        if (ret == 0) {
            peer.state = PeerState::Connected;
            fd_to_peers[peer.fd] = index;
            add(peer.fd, EPOLLRDHUP, DefaultFdType::Default);
            SPDLOG_INFO("[IPCWorker] connected to peer {}: [{}:{}]", index, info.host.data(),
                        info.port.data());
            return true;
        }
        if (errno == EINPROGRESS) {
            peer.state = PeerState::Connecting;
            fd_to_peers[peer.fd] = index;
            add(peer.fd, EPOLLOUT | EPOLLRDHUP, DefaultFdType::Default);
            SPDLOG_INFO("[IPCWorker] connecting to peer {}: [{}:{}]", index, info.host.data(),
                        info.port.data());
            return true;
        }
        // this address failed, try next one
        SPDLOG_DEBUG("[IPCWorker] address failed for peer {}: {}", index, strerror(errno));
    }

    SPDLOG_WARN("[IPCWorker] all addresses failed for peer {}: [{}:{}]", index, info.host.data(),
                info.port.data());
    resetPeer(index);
    return false;
}

void IPCWorker::clearSendTrigger() {
    uint64_t val = 1;
    read(send_trigger_fd, &val, sizeof(val));
}

void IPCWorker::pullNextLink(int index) {
    auto &peer = peer_connections[index];
    peer.size = selection_queues.serializeRemoteFirstLink(index, peer.buffer,
                                                          peer.buffer + sizeof(peer.buffer));
    if (peer.size == 0) {
        peer.resetSend();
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
                     sizeof(uint16_t) - connection.bytes_read, 0);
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
            connection.bytes_read += n;
            if (connection.bytes_read == sizeof(uint16_t)) {
                connection.current_size = ntohs(connection.current_size);
                SPDLOG_DEBUG("[IPCWorker] read size {} from fd={}", connection.current_size, fd);
                connection.bytes_read = 0;

                if (connection.current_size == 0 ||
                    connection.current_size > sizeof(connection.buffer)) {
                    SPDLOG_ERROR(
                        "[IPCWorker] invalid frame size {} on fd={}, dropping inbound connection",
                        connection.current_size, fd);
                    onError(fd);
                    return;
                }
                connection.read_state = ReadState::ReadingData;
            }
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
                SPDLOG_DEBUG("[IPCWorker] read link [{}] from fd={}", link.link.data(), fd);
                if (link.getLinkTier() != LinkTierList::Discard) {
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

bool IPCWorker::finishConnect(int fd, int peer_index) {
    int so_error = 0;
    socklen_t len = sizeof(so_error);

    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
        SPDLOG_WARN("[IPCWorker] getsockopt(SO_ERROR) failed fd={}: {}", fd, strerror(errno));
        drop(fd);
        return false;
    }

    if (so_error != 0) {
        SPDLOG_WARN("[IPCWorker] connect failed for peer {} fd={}: {}", peer_index, fd,
                    strerror(so_error));
        drop(fd);
        return false;
    }
    SPDLOG_INFO("[IPCWorker] connected to peer {}", peer_index);
    peer_connections[peer_index].state = PeerState::Connected;
    return true;
}

void IPCWorker::shutdownAll() {
    if (listen_fd != -1) {
        remove(listen_fd);
        ::close(listen_fd);
        listen_fd = -1;
    }

    if (send_trigger_fd != -1) {
        remove(send_trigger_fd);
        ::close(send_trigger_fd);
        send_trigger_fd = -1;
    }

    for (auto it = inbound_connections.begin(); it != inbound_connections.end(); ++it) {
        shutdown(it->key, SHUT_WR);
        remove(it->key);
        ::close(it->key);
    }
    inbound_connections.clear();

    for (int i = 0; i < peer_connections.size(); ++i) {
        if (i == machine_id) {
            continue;
        }
        if (peer_connections[i].fd != -1) {
            shutdown(peer_connections[i].fd, SHUT_WR);
        }
        resetPeer(i);
    }
}