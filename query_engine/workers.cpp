#include "workers.h"
#include "ConstraintSolver.h"
#include "helpers.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>

namespace {

constexpr int SHARD_CONNECT_TIMEOUT_MS = 1200;
constexpr int SHARD_IO_TIMEOUT_MS = 2000;

} // namespace

LocalRankedResults execute_local_query(const Self::string &query) {
    LocalRankedResults local;

    SharedState request_state;
    request_state.query = &query;
    request_state.chunk_paths = &index_locations;

    constexpr size_t max_worker_threads = 16;
    constexpr size_t num_ranker_threads = 8;

    // Second argument is the total number of chunks to be searched, not the number of threads to make
    // It is used for the timer's completion condition
    request_state.ranker = Self::SharedPtr<QueryRanker>::make(query, request_state.chunk_paths->size(), num_ranker_threads);

    const auto worker_count = std::min(max_worker_threads, index_locations.size());
    Self::vector<pthread_t> threads(worker_count);

    auto start = std::chrono::high_resolution_clock::now();

    for (size_t i = 0; i < worker_count; ++i) {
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
                request_state.successful_tasks, request_state.total_matches,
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

int connect_to_shard(const Self::string &host, const Self::string &port, const Self::string &endpoint) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo *addr_list = nullptr;
    if (getaddrinfo(host.cstr(), port.cstr(), &hints, &addr_list) != 0) {
        SPDLOG_WARN("[coordinator] getaddrinfo failed endpoint={}", endpoint.cstr());
        return -1;
    }

    int sock = -1;
    for (addrinfo *node = addr_list; node != nullptr; node = node->ai_next) {
        sock = socket(node->ai_family, node->ai_socktype, node->ai_protocol);
        if (sock < 0) {
            continue;
        }

        const int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0 || fcntl(sock, F_SETFL, flags | O_NONBLOCK) != 0) {
            close(sock);
            sock = -1;
            continue;
        }

        int connect_rc = connect(sock, node->ai_addr, static_cast<socklen_t>(node->ai_addrlen));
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

        if (connect_rc == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }
    freeaddrinfo(addr_list);

    if (sock < 0) {
        SPDLOG_WARN("[coordinator] connect failed at endpoint={}", endpoint.cstr());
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
            SPDLOG_WARN("[coordinator] recv poll error: recv_ok={} revents=0x{:x} rc={} errno={} endpoint={}",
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
        SPDLOG_WARN("[coordinator] recv() failed n={} errno={} err='{}' endpoint={}",
                    n, errno, strerror(errno), endpoint.cstr());
        recv_ok = false;
        break;
    }

    if (!recv_ok) {
        SPDLOG_WARN("[coordinator] shard recv timeout/failure endpoint={}", endpoint.cstr());
        return false;
    }
    return true;
}

bool parse_shard_response(const Self::string &raw_response, const Self::string &endpoint, size_t &total_matches, Self::vector<RemoteRankedResult> &results) {
    const auto header_end = raw_response.find("\r\n\r\n");
    if (header_end == Self::string::npos) {
        SPDLOG_WARN("[coordinator] malformed HTTP response endpoint={}", endpoint.cstr());
        return false;
    }

    const auto status_end = raw_response.find("\r\n");
    const Self::string status_line =
        status_end == Self::string::npos ? raw_response : raw_response.substr(0, status_end);
    if (status_line.find("200") == Self::string::npos) {
        SPDLOG_WARN("[coordinator] shard returned non-200 endpoint={} status='{}'",
                    endpoint.cstr(), status_line.cstr());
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

    Self::string host;
    Self::string port;
    if (!parse_endpoint(task->endpoint, host, port)) {
        SPDLOG_WARN("[coordinator] invalid shard endpoint={}", task->endpoint.cstr());
        return nullptr;
    }

    int sock = connect_to_shard(host, port, task->endpoint);
    if (sock < 0) {
        return nullptr;
    }

    const Self::string encoded_query = url_encode_query_value(task->query);
    Self::string request = "GET /internal/search?q=";
    request += encoded_query;
    request += "&k=";
    request += Self::to_string(task->top_k);
    request += " HTTP/1.1\r\nHost: ";
    request += host;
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

        ConstraintSolver constraint_solver(*state->query, chunk_path, state->ranker);
        size_t local_match_count = constraint_solver.getLocalMatchCount();
        double time_taken = constraint_solver.getTime();

        pthread_mutex_lock(&state->state_mutex);
        state->successful_tasks++;
        state->total_matches += local_match_count;
        pthread_mutex_unlock(&state->state_mutex);
    }

    return nullptr;
}


// void handle_request(int talk_socket) {
//     SPDLOG_INFO("[handle_request] accepted socket={}", talk_socket);

//     Self::string request_line;
//     if (!read_request_line(talk_socket, request_line)) {
//         SPDLOG_WARN("[handle_request] failed reading request line socket={}", talk_socket);
//         close(talk_socket);
//         return;
//     }
//     SPDLOG_INFO("[handle_request] request line='{}'", request_line.cstr());

//     const auto first_space = request_line.find(" ");
//     if (first_space == Self::string::npos) {
//         SPDLOG_WARN("[handle_request] malformed request line");
//         close(talk_socket);
//         return;
//     }

//     const auto action = request_line.substr(0, first_space);
//     auto remaining = request_line.substr(first_space + 1);
//     remaining = remaining.substr(0, remaining.find_first_of(" \r\n"));

//     const auto query_pos = remaining.find("?");
//     const auto path = remaining.substr(0, query_pos);
//     const auto search_query =
//         query_pos == Self::string::npos ? Self::string() : remaining.substr(query_pos + 1);

//     SPDLOG_INFO("[handle_request] parsed action={} path={} raw_query='{}'", action.cstr(),
//                 path.cstr(), search_query.cstr());

//     if (action != "GET" || !SafePath(path.cstr())) {
//         SPDLOG_INFO("[handle_request] rejected request action/path");
//         close(talk_socket);
//         return;
//     }

//     const auto query_items = parse_query_items(search_query);
//     const auto maybe_query = decode_query_value(query_items, "q");
//     if (!maybe_query.has_value()) {
//         SPDLOG_INFO("[handle_request] GET request did not include 'q' parameter");
//         send_http_error_response(talk_socket, 400, "Bad Request", "Missing q parameter\n");
//         close(talk_socket);
//         return;
//     }

//     auto query = maybe_query.value();
//     for (size_t i = 0; i < query.size(); ++i) {
//         if (query[i] >= 'A' && query[i] <= 'Z') {
//             query[i] = static_cast<char>(query[i] - 'A' + 'a');
//         }
//     }

//     bool is_internal_request = (path == "/internal/search");
//     size_t requested_k = MAX_RESULTS;
//     if (const auto maybe_k = decode_query_value(query_items, "k"); maybe_k.has_value()) {
//         requested_k = static_cast<size_t>(std::strtoull(maybe_k.value().cstr(), nullptr, 10));
//         if (requested_k == 0) {
//             requested_k = MAX_RESULTS;
//         }
//     }

//     if (distributed_query_mode && !is_internal_request) {
//         SPDLOG_INFO("[coordinator] fanout query='{}' shard_count={} top_k={}", query.cstr(),
//                     shard_endpoints.size(), requested_k);

//         Self::vector<ShardTask> tasks;
//         tasks.reserve(shard_endpoints.size());
//         for (size_t i = 0; i < shard_endpoints.size(); ++i) {
//             ShardTask task;
//             task.endpoint = shard_endpoints[i];
//             task.query = query;
//             task.top_k = requested_k;
//             tasks.pushBack(std::move(task));
//         }

//         Self::vector<pthread_t> shard_threads(tasks.size());
//         for (size_t i = 0; i < tasks.size(); ++i) {
//             pthread_create(&shard_threads[i], nullptr, shard_task_thread, &tasks[i]);
//         }
//         for (size_t i = 0; i < tasks.size(); ++i) {
//             pthread_join(shard_threads[i], nullptr);
//         }

//         size_t total_matches = 0;
//         Self::vector<RemoteRankedResult> merged;
//         size_t successful_shards = 0;
//         for (const auto &task : tasks) {
//             if (!task.ok) {
//                 continue;
//             }
//             successful_shards++;
//             total_matches += task.total_matches;
//             for (const auto &result : task.results) {
//                 merged.pushBack(result);
//             }
//         }

//         if (successful_shards == 0) {
//             SPDLOG_WARN("[coordinator] all shard requests failed");
//             send_http_error_response(talk_socket, 502, "Bad Gateway",
//                                      "No shard query responses available\n");
//             close(talk_socket);
//             return;
//         }

//         std::sort(merged.begin(), merged.end(),
//                   [](const RemoteRankedResult &a, const RemoteRankedResult &b) {
//                       return a.score > b.score;
//                   });

//         const Self::string body = build_external_response_body(total_matches, merged, requested_k);
//         send_http_json_response(talk_socket, body);
//     } else {
//         LocalRankedResults local = execute_local_query(query);
//         Self::vector<RemoteRankedResult> flattened =
//             convert_local_ranked_results(local.ranked_results);

//         SPDLOG_INFO("[handle_request_thread] back in workers");

//         const Self::string body =
//             is_internal_request
//                 ? build_internal_response_body(local.total_matches, flattened, requested_k)
//                 : build_external_response_body(local.total_matches, flattened, requested_k);
//         if (is_internal_request) {
//             send_http_ok_response(talk_socket, body);
//         } else {
//             send_http_json_response(talk_socket, body);
//         }
//     }

//     close(talk_socket);
//     SPDLOG_INFO("[handle_request_thread] closed socket={}", talk_socket);
    
//     return;
// }