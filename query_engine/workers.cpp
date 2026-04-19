#include "workers.h"
#include "ConstraintSolver.h"
#include "HashTable.h"
#include "helpers.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <spdlog/spdlog.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>

constexpr int SHARD_CONNECT_TIMEOUT_MS = 1200;
constexpr int SHARD_IO_TIMEOUT_MS = 2000;

struct CachedShardAddress {
    Self::string endpoint;
    Self::string host;
    sockaddr_in addr{};
};

static Self::vector<CachedShardAddress> cached_shard_addresses;

Self::HashTable<const Self::string, Self::SharedPtr<IndexChunkView>>
    high_chunk_map([](const Self::string &a, const Self::string &b) { return a == b; },
                   [](const Self::string &key) { return strHash(key); }, 4 * 1.5);


const CachedShardAddress *get_cached_shard_address(size_t shard_index) {
    return &cached_shard_addresses[shard_index];
}

bool initialize_shard_address_cache() {
    cached_shard_addresses.reserve(shard_endpoints.size());

    for (size_t i = 0; i < shard_endpoints.size(); ++i) {
        const auto &endpoint = shard_endpoints[i];

        Self::string host;
        Self::string port;
        if (!parse_endpoint(endpoint, host, port)) {
            SPDLOG_ERROR("[coordinator] invalid shard endpoint={}", endpoint.cstr());
            return false;
        }

        char *port_end = nullptr;
        const auto parsed_port = std::strtol(port.cstr(), &port_end, 10);
        if (port_end == port.cstr() || *port_end != '\0' || parsed_port <= 0 ||
            parsed_port > 65535) {
            SPDLOG_ERROR("[coordinator] invalid shard port endpoint={} port={}", endpoint.cstr(),
                         port.cstr());
            return false;
        }

        CachedShardAddress cached;
        cached.endpoint = endpoint;
        cached.host = host;
        cached.addr.sin_family = AF_INET;
        cached.addr.sin_port = htons(static_cast<uint16_t>(parsed_port));
        if (inet_pton(AF_INET, host.cstr(), &cached.addr.sin_addr) != 1) {
            SPDLOG_ERROR("[coordinator] inet_pton failed during shard cache build endpoint={} host={}",
                         endpoint.cstr(), host.cstr());
            return false;
        }

        cached_shard_addresses.pushBack(std::move(cached));
    }

    SPDLOG_INFO("[coordinator] initialized shard address cache entries={}", cached_shard_addresses.size());
    return true;
}

LocalRankedResults execute_local_query(const Self::string &query) {
    LocalRankedResults local;

    SharedState request_state;
    request_state.query = &query;
    request_state.chunk_paths = &index_locations;

    constexpr size_t max_worker_threads = 16;
    constexpr size_t num_ranker_threads = 8;

    // Second argument is the total number of chunks to be searched, not the number of threads to
    // make It is used for the timer's completion condition
    request_state.ranker = Self::SharedPtr<QueryRanker>::make(
        query, request_state.chunk_paths->size(), num_ranker_threads);

    // const auto worker_count = std::min(max_worker_threads, index_locations.size());
    const auto worker_count = index_locations.size();
    Self::vector<pthread_t> threads(worker_count);

    auto start = std::chrono::high_resolution_clock::now();

    for (auto i = 0; i < worker_count; ++i) {
        pthread_create(&threads[i], nullptr, worker_thread, &request_state);
    }

    request_state.ranker->start_timer();

    for (size_t i = 0; i < worker_count; ++i) {
        pthread_join(threads[i], nullptr);
    }

    local.total_matches = request_state.total_matches;
    local.ranked_results = request_state.ranker->get_results();

    SPDLOG_INFO("[execute_local_query] local query done successful tasks={} total_matches={} "
                "ranked_results={}",
                request_state.successful_tasks.load(), request_state.total_matches.load(),
                local.ranked_results.size());

    return local;
}

Self::vector<RemoteRankedResult>
convert_local_ranked_results(Self::vector<Self::UniquePtr<RankedDocument>> &ranked_results) {
    Self::vector<RemoteRankedResult> results;
    results.resize(ranked_results.size());

    for (size_t i = 0; i < ranked_results.size(); ++i) {
        Self::string title;
        for (size_t j = 0; j < ranked_results[i]->title.size(); ++j) {
            if (j > 0)
                title += " ";
            title += ranked_results[i]->title[j];
        }
        Self::string desc;
        for (size_t j = 0; j < ranked_results[i]->description.size(); ++j) {
            if (j > 0)
                desc += " ";
            desc += ranked_results[i]->description[j];
        }
        results[i].url = ranked_results[i]->url;
        results[i].title = std::move(title);
        results[i].description = std::move(desc);
        results[i].score = ranked_results[i]->score;
    }

    // while (!ranked_results.empty()) {
    //     auto ranked = ranked_results.popBack();
    //     RemoteRankedResult item;
    //     item.url = Self::string(ranked->url.data());
    //     item.score = ranked->score;
    //     SPDLOG_INFO("[convert_local_ranked_results] item url = {}, item score = {}",
    //     item.url.cstr(), item.score); results.emplaceBack(item);
    //     SPDLOG_INFO("[convert_local_ranked_results] finished pushing into globally ranked
    //     results");
    // }

    SPDLOG_INFO("[convert_local_ranked_results] finished");

    return results;
}

int connect_to_shard(const sockaddr_in &addr, const Self::string &endpoint) {
    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock < 0) {
        SPDLOG_WARN("[coordinator] socket() failed endpoint={}: {}", endpoint.cstr(), strerror(errno));
        return -1;
    }

    // Set non blocking
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags < 0 || fcntl(sock, F_SETFL, flags | O_NONBLOCK) != 0) {
        close(sock);
        SPDLOG_WARN("[coordinator] fcntl() failed endpoint={}: {}", endpoint.cstr(), strerror(errno));
        return -1;
    }

    int connect_rc =
        connect(sock, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr));
    if (connect_rc != 0 && errno == EINPROGRESS) {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLOUT;
        while (true) {
            connect_rc = poll(&pfd, 1, SHARD_CONNECT_TIMEOUT_MS);
            if (connect_rc > 0) {
                break;
            }
            if (connect_rc == 0 || errno != EINTR) {
                connect_rc = -1;
                break;
            }
        }
        if (connect_rc > 0) {
            if ((pfd.revents & POLLERR) || (pfd.revents & POLLHUP) ||
                (pfd.revents & POLLNVAL) || !(pfd.revents & POLLOUT)) {
                connect_rc = -1;
            } else {
                int so_error = 0;
                socklen_t so_error_len = sizeof(so_error);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &so_error, &so_error_len) != 0 ||
                    so_error != 0) {
                    connect_rc = -1;
                } else {
                    connect_rc = 0;
                }
            }
        }
    }

    if (connect_rc != 0) {
        SPDLOG_WARN("[coordinator] connect failed at endpoint={}: {}", endpoint.cstr(), strerror(errno));
        close(sock);
        return -1;
    }
    return sock;
}

bool send_shard_request(int sock, const Self::string &request, const Self::string &endpoint) {
    size_t sent = 0;
    bool send_ok = true;
    while (sent < request.size()) {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLOUT;

        int rc = 0;
        while (true) {
            rc = poll(&pfd, 1, SHARD_IO_TIMEOUT_MS);
            if (rc > 0) {
                break;
            }
            if (rc == 0 || errno != EINTR) {
                send_ok = false;
                break;
            }
        }
        if (!send_ok || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) ||
            !(pfd.revents & POLLOUT)) {
            send_ok = false;
            break;
        }

        const ssize_t n = send(sock, request.cstr() + sent, request.size() - sent, 0);
        if (n > 0) {
            sent += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            continue;
        }
        send_ok = false;
        break;
    }

    if (!send_ok) {
        SPDLOG_WARN("[coordinator] failed to send request to endpoint={}", endpoint.cstr());
        return false;
    }
    return true;
}

bool recv_shard_response(int sock, Self::string &raw_response, const Self::string &endpoint) {
    bool recv_ok = true;
    char buffer[4096];
    while (true) {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLIN;

        int rc = 0;
        while (true) {
            rc = poll(&pfd, 1, SHARD_IO_TIMEOUT_MS);
            if (rc > 0) {
                break;
            }
            if (rc == 0 || errno != EINTR) {
                recv_ok = false;
                break;
            }
        }
        if (!recv_ok || (pfd.revents & POLLNVAL) ||
            ((pfd.revents & POLLERR) && !(pfd.revents & POLLIN))) {
            SPDLOG_WARN("[coordinator] recv poll error: recv_ok={} revents=0x{:x} rc={} errno={} "
                        "endpoint={}",
                        recv_ok, pfd.revents, rc, errno, endpoint.cstr());
            recv_ok = false;
            break;
        }

        // Allow recv() to drain the socket
        if (!(pfd.revents & (POLLIN | POLLHUP))) {
            continue;
        }

        const ssize_t n = recv(sock, buffer, sizeof(buffer), 0);
        if (n > 0) {
            raw_response.append(buffer, static_cast<size_t>(n));
            continue;
        }
        if (n == 0) {
            SPDLOG_INFO("[coordinator] Done receiving from endpoint={}, got {} bytes",
                        endpoint.cstr(), raw_response.size());
            break;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            continue;
        }
        SPDLOG_WARN("[coordinator] recv() failed n={} errno={} err='{}' endpoint={}", n, errno,
                    strerror(errno), endpoint.cstr());
        recv_ok = false;
        break;
    }

    if (!recv_ok) {
        SPDLOG_WARN("[coordinator] shard recv timeout/failure endpoint={}", endpoint.cstr());
        return false;
    }
    return true;
}

bool parse_shard_response(const Self::string &raw_response, const Self::string &endpoint,
                          size_t &total_matches, Self::vector<RemoteRankedResult> &results) {
    const auto header_end = raw_response.find("\r\n\r\n");
    if (header_end == Self::string::npos) {
        SPDLOG_WARN("[coordinator] malformed HTTP response endpoint={}", endpoint.cstr());
        return false;
    }

    const auto status_end = raw_response.find("\r\n");
    const Self::string status_line =
        status_end == Self::string::npos ? raw_response : raw_response.substr(0, status_end);
    if (status_line.find("200") == Self::string::npos) {
        SPDLOG_WARN("[coordinator] shard returned non-200 endpoint={} status='{}'", endpoint.cstr(),
                    status_line.cstr());
        return false;
    }

    const Self::string body = raw_response.substr(header_end + 4);
    if (!parse_internal_body(body, total_matches, results)) {
        SPDLOG_WARN("[coordinator] unable to parse shard body endpoint={}", endpoint.cstr());
        return false;
    }
    return true;
}

void *shard_task_thread(void *arg) {
    auto *task = reinterpret_cast<ShardTask *>(arg);
    if (!task) {
        return nullptr;
    }

    task->ok = false;
    task->total_matches = 0;
    task->results.clear();

    const auto *cached = get_cached_shard_address(task->shard_index);
    if (!cached || cached->endpoint != task->endpoint) {
        SPDLOG_WARN("[coordinator] missing shard cache entry endpoint={} index={}",
                    task->endpoint.cstr(), task->shard_index);
        return nullptr;
    }

    int sock = connect_to_shard(cached->addr, task->endpoint);
    if (sock < 0) {
        return nullptr;
    }

    const Self::string encoded_query = url_encode_query_value(task->query);
    Self::string request = "GET /internal/search?q=";
    request += encoded_query;
    request += "&k=";
    request += Self::to_string(task->top_k);
    request += " HTTP/1.1\r\nHost: ";
    request += cached->host;
    request += "\r\nConnection: close\r\n\r\n";

    if (!send_shard_request(sock, request, task->endpoint)) {
        close(sock);
        return nullptr;
    }

    Self::string raw_response;
    if (!recv_shard_response(sock, raw_response, task->endpoint)) {
        close(sock);
        return nullptr;
    }

    close(sock);

    if (!parse_shard_response(raw_response, task->endpoint, task->total_matches, task->results)) {
        return nullptr;
    }

    task->ok = true;
    return nullptr;
}

void *worker_thread(void *arg) {
    auto *state = reinterpret_cast<SharedState *>(arg);
    if (!state || !state->query || !state->chunk_paths) {
        return nullptr;
    }

    while (true) {
        const size_t chunk_idx = state->next_chunk_idx.fetch_add(1, std::memory_order_relaxed);
        if (chunk_idx >= state->chunk_paths->size()) {
            break;
        }

        const Self::string &chunk_path = (*state->chunk_paths)[chunk_idx];


        Self::SharedPtr<IndexChunkView> chunk_view;

        if(!high_chunk_map.Find(chunk_path)) {
            //then we must create the chunk view
            chunk_view = Self::SharedPtr<IndexChunkView>::make(chunk_path);
        } else {
            // we can just use the existing chunk view
            chunk_view = high_chunk_map[chunk_path];
        }

        ConstraintSolver constraint_solver(*state->query, chunk_view, state->ranker);
        size_t local_match_count = constraint_solver.getLocalMatchCount();
        double time_taken = constraint_solver.getTime();
        SPDLOG_INFO("Constraint Solver thread finished chunk {} in {} ms", chunk_idx, time_taken);

        state->successful_tasks.fetch_add(1, std::memory_order_relaxed);
        state->total_matches.fetch_add(local_match_count, std::memory_order_relaxed);
    }

    return nullptr;
}

EpollShardCoordinator::EpollShardCoordinator(const Self::string &query, size_t requested_k)
    : EpollLoop(static_cast<int>(shard_endpoints.size()) + 1),
      connections([](const int a, const int b) { return a == b; },
                  [](const int key) { return static_cast<uint64_t>(std::hash<int>{}(key)); },
                  static_cast<size_t>(shard_endpoints.size() * 1.5)),
      query(query), requested_k(requested_k) {
    initConnections();
}

EpollShardCoordinator::~EpollShardCoordinator() {
    for (auto it = connections.begin(); it != connections.end(); ++it) {
        int fd = (*it).key;
        EpollLoop::remove(fd);
        ::close(fd);
    }
}

void EpollShardCoordinator::drop(int fd) {
    EpollLoop::remove(fd);
    connections.erase(fd);
    ::close(fd);
}

void EpollShardCoordinator::initConnections() {
    SPDLOG_INFO("[EpollShardCoordinator] fanout query='{}' shard_count={} top_k={}", query.cstr(),
                shard_endpoints.size(), requested_k);

    for (size_t i = 0; i < shard_endpoints.size(); ++i) {
        const auto *cached = get_cached_shard_address(i);
        if (!cached || cached->endpoint != shard_endpoints[i]) {
            SPDLOG_WARN("[EpollShardCoordinator] missing cache for shard={} endpoint={}", i,
                        shard_endpoints[i].cstr());
            continue;
        }

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) {
            SPDLOG_WARN("[EpollShardCoordinator] socket() failed shard={}: {}", i, strerror(errno));
            continue;
        }
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0 || fcntl(sock, F_SETFL, flags | O_NONBLOCK) != 0) {
            SPDLOG_WARN("[EpollShardCoordinator] fcntl failed shard={}: {}", i, strerror(errno));
            ::close(sock);
            continue;
        }

        // Build the HTTP request
        const Self::string encoded_query = url_encode_query_value(query);
        Self::string request = "GET /internal/search?q=";
        request += encoded_query;
        request += "&k=";
        request += Self::to_string(requested_k);
        request += " HTTP/1.1\r\nHost: ";
        request += cached->host;
        request += "\r\nConnection: close\r\n\r\n";

        ShardConnection conn;
        conn.shard_index = i;
        conn.endpoint = shard_endpoints[i];
        conn.request = std::move(request);

        int rc = connect(sock, reinterpret_cast<const sockaddr *>(&cached->addr),
                         sizeof(cached->addr));
        if (rc == 0) {
            conn.state = ShardPhase::Sending;
        } else if (errno == EINPROGRESS) {
            conn.state = ShardPhase::Connecting;
        } else {
            SPDLOG_WARN("[EpollShardCoordinator] connect() failed shard={}: {}", i, strerror(errno));
            ::close(sock);
            continue;
        }

        connections[sock] = std::move(conn);
        add(sock, EPOLLOUT, ShardFdType::Shard);
    }
}

void EpollShardCoordinator::onWritable(int fd) {
    auto *entry = connections.Find(fd);
    if (!entry) {
        drop(fd);
        return;
    }
    auto &conn = entry->value;
    switch (conn.state) {
    case ShardPhase::Connecting:
        checkConnect(fd, conn);
        break;
    case ShardPhase::Sending:
        trySend(fd, conn);
        break;
    default:
        break;
    }
}

void EpollShardCoordinator::onReadable(int fd) {
    auto *entry = connections.Find(fd);
    if (!entry) {
        drop(fd);
        return;
    }
    auto &conn = entry->value;
    if (conn.state == ShardPhase::Receiving) {
        tryRecv(fd, conn);
    }
}

void EpollShardCoordinator::onError(int fd) {
    auto *entry = connections.Find(fd);
    if (entry) {
        SPDLOG_WARN("[EpollShardCoordinator] error shard={}", entry->value.shard_index);
        entry->value.state = ShardPhase::Failed;
    }
    drop(fd);
}

void EpollShardCoordinator::onIdle() {}

void EpollShardCoordinator::checkConnect(int fd, ShardConnection &conn) {
    int so_error = 0;
    socklen_t so_len = sizeof(so_error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &so_len) != 0 || so_error != 0) {
        SPDLOG_WARN("[EpollShardCoordinator] connect getsockopt error shard={} err={}",
                    conn.shard_index, so_error ? strerror(so_error) : strerror(errno));
        conn.state = ShardPhase::Failed;
        drop(fd);
        return;
    }
    conn.state = ShardPhase::Sending;
    trySend(fd, conn);
}

void EpollShardCoordinator::trySend(int fd, ShardConnection &conn) {
    while (conn.bytes_sent < conn.request.size()) {
        ssize_t n = send(fd, conn.request.cstr() + conn.bytes_sent,
                         conn.request.size() - conn.bytes_sent, MSG_NOSIGNAL);
        if (n > 0) {
            conn.bytes_sent += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return;
        }
        SPDLOG_WARN("[EpollShardCoordinator] send failed shard={}: {}", conn.shard_index,
                    strerror(errno));
        conn.state = ShardPhase::Failed;
        drop(fd);
        return;
    }

    conn.state = ShardPhase::Receiving;
    mod(fd, EPOLLIN);
}

void EpollShardCoordinator::tryRecv(int fd, ShardConnection &conn) {
    char buf[4096];
    while (true) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            conn.raw_response.append(buf, static_cast<size_t>(n));
            continue;
        }
        if (n == 0) {
            size_t shard_matches = 0;
            Self::vector<RemoteRankedResult> shard_results;
            if (!conn.raw_response.empty() &&
                parse_shard_response(conn.raw_response, conn.endpoint, shard_matches,
                                     shard_results)) {
                SPDLOG_INFO("[EpollShardCoordinator] shard={} done total_matches={} results={}",
                            conn.shard_index, shard_matches, shard_results.size());
                total_matches += shard_matches;
                for (auto &r : shard_results) {
                    merged.pushBack(std::move(r));
                }
                successful_shards++;
            }
            drop(fd);
            return;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }
        if (errno == EINTR) {
            continue;
        }
        SPDLOG_WARN("[EpollShardCoordinator] recv failed shard={}: {}", conn.shard_index,
                    strerror(errno));
        drop(fd);
        return;
    }
}

void EpollShardCoordinator::aggregate() {
    if (successful_shards == 0 && shard_endpoints.size() > 0) {
        SPDLOG_WARN("[EpollShardCoordinator] all shard requests failed");
    }

    std::sort(merged.begin(), merged.end(),
              [](const RemoteRankedResult &a, const RemoteRankedResult &b) {
                  return a.score > b.score;
              });

    SPDLOG_INFO("[EpollShardCoordinator] done successful_shards={} total_matches={} "
                "merged_results={}",
                successful_shards, total_matches, merged.size());
}

void execute_distributed_query_epoll(const Self::string &query, size_t requested_k,
                                     size_t &total_matches,
                                     Self::vector<RemoteRankedResult> &merged) {
    if (shard_endpoints.size() == 0) {
        total_matches = 0;
        merged.clear();
        return;
    }

    constexpr int TOTAL_TIMEOUT_MS = SHARD_CONNECT_TIMEOUT_MS + SHARD_IO_TIMEOUT_MS;

    EpollShardCoordinator coordinator(query, requested_k);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(TOTAL_TIMEOUT_MS);
    while (true) {
        auto now = std::chrono::steady_clock::now();
        int remaining_ms =
            static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        if (remaining_ms <= 0)
            break;
        if (!coordinator.poll(remaining_ms))
            break;
    }
    coordinator.aggregate();

    total_matches = coordinator.getTotalMatches();
    merged = std::move(coordinator.getMergedResults());
}
