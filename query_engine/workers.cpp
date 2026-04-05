#include "workers.h"
#include "ConstraintSolver.h"
#include "helpers.h"
#include <algorithm>
#include <spdlog/spdlog.h>
#include <unistd.h>

void *worker_thread(void *arg) {
    auto *state = reinterpret_cast<SharedState *>(arg);
    if (!state || !state->query || !state->chunk_paths) {
        return nullptr;
    }

    while (true) {
        pthread_mutex_lock(&state->state_mutex);
        const size_t chunk_idx = state->next_chunk_idx;
        if (chunk_idx < state->chunk_paths->size()) {
            state->next_chunk_idx++;
        }
        pthread_mutex_unlock(&state->state_mutex);

        if (chunk_idx >= state->chunk_paths->size()) {
            break;
        }

        const Self::string &chunk_path = (*state->chunk_paths)[chunk_idx];
        SPDLOG_INFO("[worker] starting chunk={} query='{}'", chunk_path.cstr(),
                    state->query->cstr());

        ConstraintSolver constraint_solver(*state->query, chunk_path);
        if (!constraint_solver.isValid()) {
            SPDLOG_INFO("[worker] invalid query/chunk for chunk={}", chunk_path.cstr());
            continue;
        }

        size_t local_match_count = 0;
        while (Self::UniquePtr<PageObject> matching_document =
                   constraint_solver.getNextDocument()) {
            local_match_count++;
            state->ranker->push_page(std::move(matching_document));
        }

        pthread_mutex_lock(&state->state_mutex);
        state->successful_tasks++;
        state->total_matches += local_match_count;
        pthread_mutex_unlock(&state->state_mutex);

        SPDLOG_INFO("[worker] finished chunk={} matched_docs={}", chunk_path.cstr(),
                    local_match_count);
    }

    return nullptr;
}

void *handle_request(void *arg) {
    auto *socket_ptr = reinterpret_cast<int *>(arg);
    const int talk_socket = *socket_ptr;
    delete socket_ptr;

    SPDLOG_INFO("[main] accepted socket={}", talk_socket);

    Self::string request_line;
    if (!read_request_line(talk_socket, request_line)) {
        SPDLOG_WARN("[main] failed reading request line socket={}", talk_socket);
        close(talk_socket);
        return nullptr;
    }
    SPDLOG_INFO("[main] request line='{}'", request_line.cstr());

    const auto first_space = request_line.find(" ");
    if (first_space == Self::string::npos) {
        SPDLOG_WARN("[main] malformed request line");
        close(talk_socket);
        return nullptr;
    }

    const auto action = request_line.substr(0, first_space);
    auto remaining = request_line.substr(first_space + 1);
    remaining = remaining.substr(0, remaining.find_first_of(" \r\n"));

    const auto query_pos = remaining.find("?");
    const auto path = remaining.substr(0, query_pos);
    const auto search_query =
        query_pos == Self::string::npos ? Self::string() : remaining.substr(query_pos + 1);

    SPDLOG_INFO("[main] parsed action={} path={} raw_query='{}'", action.cstr(), path.cstr(),
                search_query.cstr());

    if (action != "GET" || !SafePath(path.cstr())) {
        SPDLOG_INFO("[main] rejected request action/path");
        close(talk_socket);
        return nullptr;
    }

    const auto query_items = parse_query_items(search_query);
    const auto maybe_query = decode_query_value(query_items, "q");
    if (!maybe_query.has_value()) {
        SPDLOG_INFO("[main] GET request did not include 'q' parameter");
        close(talk_socket);
        return nullptr;
    }

    const auto query = maybe_query.value();
    SPDLOG_INFO("[main] decoded query='{}'", query.cstr());

    SharedState request_state;
    request_state.query = &query;
    request_state.chunk_paths = &index_locations;
    request_state.ranker = Self::UniquePtr<QueryRanker>::make(query);

    constexpr size_t max_worker_threads = 1;
    const auto worker_count = std::min(max_worker_threads, index_locations.size());
    Self::vector<pthread_t> threads(worker_count);

    for (size_t i = 0; i < worker_count; ++i) {
        pthread_create(&threads[i], nullptr, worker_thread, &request_state);
    }
    for (size_t i = 0; i < worker_count; ++i) {
        pthread_join(threads[i], nullptr);
    }

    Self::vector<Self::UniquePtr<RankedDocument>> results = request_state.ranker->get_results();

    SPDLOG_INFO("[main] workers done successful tasks={} total_matches={} ranked_results={}",
                request_state.successful_tasks, request_state.total_matches, results.size());

    const auto body = build_response_body(query, request_state.total_matches, std::move(results));
    Self::string response;
    response += "HTTP/1.1 200 OK\r\n";
    response += "Content-Type: text/plain\r\n";
    response += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    response += "Access-Control-Allow-Origin: *\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;

    sendall(talk_socket, response);
    SPDLOG_INFO("[main] response sent bytes={}", response.size());

    close(talk_socket);
    SPDLOG_INFO("[main] closed socket={}", talk_socket);
    return nullptr;
}