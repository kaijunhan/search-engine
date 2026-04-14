#include "workers.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <cxxopts.hpp>
#include <iostream>
#include <netinet/in.h>
#include <pthread.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;
using namespace Self;

// curl -v "http://127.0.0.1:8080/search?q=cat+bird"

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

        // trim leading whitespace
        size_t start = 0;
        while (start < line.size() && is_whitespace(line[start])) {
            ++start;
        }
        if (start == line.size()) {
            continue;
        }

        // trim trailing whitespace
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

int main(int argc, char **argv) {
    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);

    cxxopts::Options options("QueryEngine", "Serves search queries over HTTP");
    options.add_options()("h,help", "Print help")("p,port", "Port to listen on",
                                                  cxxopts::value<int>())(
        "s,shards", "File containing shard endpoints (one host:port per line)",
        cxxopts::value<std::string>()->default_value(""))("i,indexlocation", "Index Location",
                                                          cxxopts::value<std::string>());

    auto result = options.parse(argc, argv);
    if (result["help"].as<bool>()) {
        cout << options.help() << endl;
        return 0;
    }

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
    SPDLOG_INFO("[main] startup configuration port={} rootdirectory={} chunks={}", port,
                index_location_path.cstr(), index_locations.size());
    SPDLOG_INFO("[main] distributed_query_mode={} shard_count={}", distributed_query_mode,
                shard_endpoints.size());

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

        auto *socket_arg = new int(talk_socket);
        pthread_t request_thread;
        if (pthread_create(&request_thread, nullptr, handle_request_thread, socket_arg) != 0) {
            SPDLOG_ERROR("[main] pthread_create() failed for socket={} errno={} err='{}'",
                         talk_socket, errno, strerror(errno));
            close(talk_socket);
            delete socket_arg;
            continue;
        }
        pthread_detach(request_thread);
    }

    close(listen_socket);
    return 0;
}
