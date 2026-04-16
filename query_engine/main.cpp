#include "helpers.h"
#include "workers.h"
#include <arpa/inet.h>
#include <chrono>
#include <cxxopts.hpp>
#include <iomanip>
#include <netinet/in.h>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;
using namespace Self;

Self::vector<Self::string> index_locations;
Self::vector<Self::string> shard_endpoints;
bool distributed_query_mode = false;

static bool is_whitespace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static Self::vector<Self::string> parse_shard_endpoints_file(const Self::string &filepath) {
    Self::vector<Self::string> endpoints;
    if (filepath.empty()) {
        return endpoints;
    }
    FILE *f = fopen(filepath.cstr(), "r");
    if (!f) {
        SPDLOG_ERROR("[main] failed to open shards file: {}", filepath.cstr());
        return endpoints;
    }

    constexpr auto buffer_size = 256;
    char buf[buffer_size];
    while (fgets(buf, buffer_size, f)) {
        Self::string line(buf);

        size_t start = 0;
        while (start < line.size() && is_whitespace(line[start])) {
            ++start;
        }
        if (start == line.size()) {
            continue;
        }

        size_t end = line.size();
        while (end > start && is_whitespace(line[end - 1])) {
            --end;
        }

        if (end > start) {
            endpoints.pushBack(line.substr(start, end - start));
        }
    }

    fclose(f);
    return endpoints;
}

static void run_cli_mode() {
    SPDLOG_INFO("[cli] interactive query mode started (type 'exit' or 'quit' to stop)");

    Self::string input;
    while (true) {
        std::cout << "Type your query: " << std::flush;
        if (!Self::getline(std::cin, input)) {
            std::cout << "\n";
            break;
        }

        if (input == "exit" || input == "quit") {
            break;
        }
        if (input.empty()) {
            continue;
        }

        auto query = input;
        for (size_t i = 0; i < query.size(); ++i) {
            if (query[i] >= 'A' && query[i] <= 'Z') {
                query[i] = static_cast<char>(query[i] - 'A' + 'a');
            }
        }

        const size_t requested_k = MAX_RESULTS;
        auto start = std::chrono::high_resolution_clock::now();
        if (distributed_query_mode) {
            size_t total_matches = 0;
            Self::vector<RemoteRankedResult> merged;
            execute_distributed_query(query, requested_k, total_matches, merged);
            print_cli_results(total_matches, merged, requested_k);
        } else {
            LocalRankedResults local = execute_local_query(query);
            Self::vector<RemoteRankedResult> flattened =
                convert_local_ranked_results(local.ranked_results);
            print_cli_results(local.total_matches, flattened, requested_k);
        }
        auto end = std::chrono::high_resolution_clock::now();
        std::chrono::duration<double> elapsed = end - start;
        std::cout << "[info] Query finished in " << std::fixed << std::setprecision(3)
                  << elapsed.count() << " seconds.\n";
    }
}

static void *handleConnection(void *arg) {
    int talk_socket = static_cast<int>(reinterpret_cast<intptr_t>(arg));

    Self::string request_line;
    if (!read_request_line(talk_socket, request_line)) {
        SPDLOG_WARN("[handle_request] failed reading request line socket={}", talk_socket);
        close(talk_socket);
        return nullptr;
    }

    // Drain remaining HTTP headers so close() sends FIN instead of RST
    {
        char ch;
        int consecutive_crlf = 0;
        while (consecutive_crlf < 2) {
            const auto bytes = recv(talk_socket, &ch, 1, MSG_WAITALL);
            if (bytes <= 0)
                break;
            if (ch == '\n')
                consecutive_crlf++;
            else if (ch != '\r')
                consecutive_crlf = 0;
        }
    }

    SPDLOG_INFO("[handle_request] request line='{}'", request_line.cstr());

    const auto first_space = request_line.find(" ");
    if (first_space == Self::string::npos) {
        SPDLOG_WARN("[handle_request] malformed request line");
        send_http_error_response(talk_socket, 400, "Bad Request", "Malformed request line\n");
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

    SPDLOG_INFO("[handle_request] parsed action={} path={} raw_query='{}'", action.cstr(),
                path.cstr(), search_query.cstr());

    if (action != "GET" || !SafePath(path.cstr())) {
        SPDLOG_INFO("[handle_request] rejected request action/path");
        send_http_error_response(talk_socket, 400, "Bad Request", "Unsupported method or path\n");
        close(talk_socket);
        return nullptr;
    }

    const auto query_items = parse_query_items(search_query);
    const auto maybe_query = decode_query_value(query_items, "q");
    if (!maybe_query.has_value()) {
        SPDLOG_INFO("[handle_request] GET request did not include 'q' parameter");
        send_http_error_response(talk_socket, 400, "Bad Request", "Missing q parameter\n");
        close(talk_socket);
        return nullptr;
    }

    auto query = maybe_query.value();
    for (size_t i = 0; i < query.size(); ++i) {
        if (query[i] >= 'A' && query[i] <= 'Z') {
            query[i] = static_cast<char>(query[i] - 'A' + 'a');
        }
    }

    bool is_internal_request = (path == "/internal/search");
    size_t requested_k = MAX_RESULTS;
    if (const auto maybe_k = decode_query_value(query_items, "k"); maybe_k.has_value()) {
        requested_k = static_cast<size_t>(std::strtoull(maybe_k.value().cstr(), nullptr, 10));
        if (requested_k == 0) {
            requested_k = MAX_RESULTS;
        }
    }

    if (distributed_query_mode && !is_internal_request) {
        size_t remote_total_matches = 0;
        Self::vector<RemoteRankedResult> merged;
        execute_distributed_query(query, requested_k, remote_total_matches, merged);

        LocalRankedResults local = execute_local_query(query);
        Self::vector<RemoteRankedResult> local_results =
            convert_local_ranked_results(local.ranked_results);

        // Merge local and remote results
        merged.insert(merged.end(), local_results.begin(), local_results.end());
        size_t total_matches = remote_total_matches + local.total_matches;

        std::sort(merged.begin(), merged.end(),
                  [](const RemoteRankedResult &a, const RemoteRankedResult &b) {
                      return a.score > b.score;
                  });

        const Self::string body = build_external_response_body(total_matches, merged, requested_k);
        send_http_json_response(talk_socket, body);
    } else {
        LocalRankedResults local = execute_local_query(query);
        Self::vector<RemoteRankedResult> flattened =
            convert_local_ranked_results(local.ranked_results);

        SPDLOG_INFO("[handle_request_thread] back in workers");

        const Self::string body =
            is_internal_request
                ? build_internal_response_body(local.total_matches, flattened, requested_k)
                : build_external_response_body(local.total_matches, flattened, requested_k);
        if (is_internal_request) {
            send_http_ok_response(talk_socket, body);
        } else {
            send_http_json_response(talk_socket, body);
        }
    }

    close(talk_socket);
    SPDLOG_INFO("[handle_request_thread] closed socket={}", talk_socket);
    return nullptr;
}

int main(int argc, char **argv) {
    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");

    cxxopts::Options options("QueryEngine", "Serves search queries over HTTP");
    options.add_options()("h,help", "Print help")("p,port", "Port to listen on",
                                                  cxxopts::value<int>()->default_value(""))(
        "s,shards", "File containing shard endpoints (one host:port per line)",
        cxxopts::value<std::string>()->default_value(""))("i,indexlocation", "Index Location",
                                                          cxxopts::value<std::string>())(
        "cli", "Interactive command line query mode");

    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }

    const bool cli_mode = result.count("cli") > 0;
    spdlog::set_level(cli_mode ? spdlog::level::off : spdlog::level::debug);

    const auto port = result["port"].as<int>();

    auto index_location_path = Self::string(result["indexlocation"].as<std::string>().c_str());
    if (index_location_path.empty()) {
        throw std::runtime_error("Index Location needed\n");
    }

    // TODO: Change get_index_chunk_files() implementation to take input from cxxopts
    index_locations = get_index_chunk_files(index_location_path);
    shard_endpoints =
        parse_shard_endpoints_file(Self::string(result["shards"].as<std::string>().c_str()));
    distributed_query_mode = !shard_endpoints.empty();
    if (distributed_query_mode && !initialize_shard_address_cache()) {
        SPDLOG_ERROR("[main] failed to initialize shard address cache");
        return 1;
    }
    SPDLOG_INFO("[main] startup configuration port={} rootdirectory={} chunks={}", port,
                index_location_path.cstr(), index_locations.size());
    SPDLOG_INFO("[main] distributed_query_mode={} shard_count={}", distributed_query_mode,
                shard_endpoints.size());

    if (cli_mode) {
        run_cli_mode();
        return 0;
    }

    auto listen_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_socket < 0) {
        SPDLOG_ERROR("[main] socket() failed errno={} err='{}'", errno, strerror(errno));
        return 1;
    }

    int opt = 1;
    if (setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) != 0) {
        SPDLOG_ERROR("[main] setsockopt(SO_REUSEADDR) failed errno={} err='{}'", errno,
                     strerror(errno));
        close(listen_socket);
        return 1;
    }

    struct sockaddr_in listen_address{};
    listen_address.sin_family = AF_INET;
    listen_address.sin_port = htons(port);
    listen_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (::bind(listen_socket, reinterpret_cast<sockaddr *>(&listen_address),
               sizeof(listen_address)) < 0) {
        SPDLOG_ERROR("[main] bind() failed port={} errno={} err='{}'", port, errno,
                     strerror(errno));
        close(listen_socket);
        return 1;
    }

    if (listen(listen_socket, SOMAXCONN) < 0) {
        SPDLOG_ERROR("[main] listen() failed errno={} err='{}'", errno, strerror(errno));
        close(listen_socket);
        return 1;
    }

    while (true) {
        SPDLOG_INFO("[main] listening for incoming requests on port {}", port);
        const auto talk_socket = accept(listen_socket, nullptr, nullptr);
        if (talk_socket < 0) {
            SPDLOG_WARN("[main] accept() failed errno={} err='{}'", errno, strerror(errno));
            continue;
        }
        SPDLOG_INFO("[handle_request] accepted socket={}, spawning handler", talk_socket);
        pthread_t tid;
        void *arg = reinterpret_cast<void *>(static_cast<intptr_t>(talk_socket));
        int rc = pthread_create(&tid, nullptr, handleConnection, arg);
        if (rc != 0) {
            SPDLOG_ERROR("[main] pthread_create failed rc={} errno={} err='{}'", rc, errno,
                         strerror(errno));
            close(talk_socket);
            continue;
        }
        pthread_detach(tid);
    }

    close(listen_socket);

    return 0;
}
