#include "workers.h"
#include "ConstraintSolver.h"
#include "helpers.h"
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <optional>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <spdlog/spdlog.h>

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

static bool read_request_line(int talk_socket, Self::string &request_line) {
    char ch = '\0';
    while (!(request_line.size() >= 2 && request_line[request_line.size() - 2] == '\r' &&
             request_line[request_line.size() - 1] == '\n')) {
        const auto bytes = recv(talk_socket, &ch, 1, MSG_WAITALL);
        if (bytes <= 0) {
            return false;
        }
        request_line.pushBack(ch);
    }
    return true;
}

static Self::vector<SearchQuery> parse_query_items(Self::string search_query) {
    Self::vector<SearchQuery> query_items;

    while (true) {
        const auto equal_pos = search_query.find('=');
        if (equal_pos == Self::string::npos) {
            break;
        }

        const auto end_pos = search_query.find_first_of(" &\r\n");
        SearchQuery item;
        item.key = search_query.substr(0, equal_pos);
        item.value = search_query.substr(equal_pos + 1, end_pos);
        query_items.pushBack(std::move(item));

        if (end_pos == Self::string::npos) {
            break;
        }
        search_query = search_query.substr(end_pos + 1);
    }

    return query_items;
}

static std::optional<Self::string> decode_query_value(const Self::vector<SearchQuery> &query_items, const char *key) {
    for (const auto &item : query_items) {
        if (item.key != key) {
            continue;
        }

        auto value = item.value;
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '+') {
                value[i] = ' ';
            }
        }
        return UnencodeUrlEncoding(value);
    }

    return std::nullopt;
}

static Self::string build_response_body(const Self::string &query, const SharedState &request_state) {
    std::ostringstream body_stream;
    body_stream << "query: " << query.cstr() << "\n";
    body_stream << "total_matches: " << request_state.total_matches << "\n";
    body_stream << "ranked_results:\n";

    if (request_state.ranked_documents.empty()) {
        body_stream << "(no matches)\n";
    } else {
        const size_t max_results = std::min<size_t>(request_state.ranked_documents.size(), 50);
        for (size_t rank = 0; rank < max_results; ++rank) {
            body_stream << (rank + 1) << ". " << request_state.ranked_documents[rank]->url
                        << " | static=" << request_state.ranked_documents[rank]->score << "\n";
        }
    }

    const auto body_std = body_stream.str();
    return Self::string(body_std.c_str());
}

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory) {
    Self::vector<Self::string> paths;

    Self::vector<Self::string> directories = {root_directory + "/storage/working/index"};

    for (const auto &dir_path : directories) {
        SPDLOG_INFO("[main] scanning index directory={} for chunk files", dir_path.cstr());
        DIR *dir = opendir(dir_path.cstr());
        if (!dir) {
            SPDLOG_INFO("[main] unable to open index directory={} errno={} err='{}'", dir_path.cstr(),
            errno, strerror(errno));
            continue;
        }

        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (entry->d_name[0] == '.') {
                continue;
            }

            if (strncmp(entry->d_name, "index_chunk", 11) != 0) {
                continue;
            }

            Self::string full_path = dir_path + "/" + entry->d_name;

            struct stat st;
            if (stat(full_path.cstr(), &st) != 0 || !S_ISREG(st.st_mode)) {
                continue;
            }

            FILE *f = fopen(full_path.cstr(), "rb");
            if (!f) {
                continue;
            }

            uint32_t magic = 0;
            if (fread(&magic, sizeof(magic), 1, f) == 1 && magic == INDEX_CHUNK_MAGIC) {
                paths.pushBack(std::move(full_path));
                SPDLOG_INFO("[main] accepted index chunk file={}", paths[paths.size() - 1].cstr());
            }
            fclose(f);
        }

        closedir(dir);
    }

    SPDLOG_INFO("[main] discovered {} index chunk files", paths.size());

    return paths;
}

void *worker_thread(void *arg) {
    auto *state = reinterpret_cast<SharedState *>(arg);
    if (!state || !state->query || !state->chunk_paths) {
        return nullptr;
    }

    while (true) {
        const size_t chunk_idx = state->next_chunk_idx++;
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

        QueryRanker ranker(*state->query);

        size_t local_match_count = 0;
        while (Self::UniquePtr<PageObject> matching_document = std::move(constraint_solver.getNextDocument())) {
            local_match_count++;
            ranker.push_page(std::move(matching_document));
        }

        pthread_mutex_lock(&state->result_mutex);
        state->successful_tasks++;
        state->total_matches += local_match_count;
        auto results = ranker.get_results(50); //TODO: decide how many results to pull
        for (auto &ranked : results ){ 
            state->ranked_documents.pushBack(std::move(ranked));
        }
        pthread_mutex_unlock(&state->result_mutex);

        SPDLOG_INFO("[worker] finished chunk={} matched_docs={}", chunk_path.cstr(), local_match_count);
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

    constexpr size_t max_worker_threads = 8;
    const auto worker_count = std::min(max_worker_threads, index_locations.size());
    Self::vector<pthread_t> threads(worker_count);

    for (size_t i = 0; i < worker_count; ++i) {
        pthread_create(&threads[i], nullptr, worker_thread, &request_state);
    }
    for (size_t i = 0; i < worker_count; ++i) {
        pthread_join(threads[i], nullptr);
    }

    SPDLOG_INFO("[main] workers done success={}/{} total_matches={}", request_state.successful_tasks,
                index_locations.size(), request_state.total_matches);

    const auto body = build_response_body(query, request_state);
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