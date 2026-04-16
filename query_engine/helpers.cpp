#include "helpers.h"
#include "StringLib.h"
#include "workers.h"
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <dirent.h>
#include <iostream>
#include <spdlog/spdlog.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define MIME_SIZE 66

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

extern Self::HashTable<const Self::string, Self::SharedPtr<IndexChunkView>> high_chunk_map;

namespace {

    inline bool is_ascii_whitespace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    inline bool is_ascii_lower(char c) { return c >= 'a' && c <= 'z'; }

    inline char to_ascii_upper(char c) {
        if (is_ascii_lower(c)) {
            return static_cast<char>(c - 'a' + 'A');
        }
        return c;
    }

    Self::string title_case(const Self::string &input) {
        Self::string out;
        out.reserve(input.size());

        bool in_word = false;
        for (size_t i = 0; i < input.size(); ++i) {
            const char ch = input[i];
            if (is_ascii_whitespace(ch)) {
                out.pushBack(ch);
                in_word = false;
                continue;
            }

            if (!in_word) {
                out.pushBack(to_ascii_upper(ch));
                in_word = true;
            } else {
                out.pushBack(ch);
            }
        }

        return out;
    }

    Self::string capitalize_sentence(const Self::string &input) {
        Self::string out;
        out.reserve(input.size());

        bool capitalize_next = true;
        for (size_t i = 0; i < input.size(); ++i) {
            const char ch = input[i];

            if (capitalize_next && is_ascii_lower(ch)) {
                out.pushBack(to_ascii_upper(ch));
                capitalize_next = false;
                continue;
            }

            out.pushBack(ch);

            if (ch == '.' || ch == '!' || ch == '?') {
                capitalize_next = true;
            } else if (!is_ascii_whitespace(ch)) {
                capitalize_next = false;
            }
        }

        return out;
    }

} // namespace

bool read_request_line(int talk_socket, Self::string &request_line) {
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

Self::vector<Self::string> get_index_chunk_files(const Self::string &index_location_path) {
    Self::vector<Self::string> paths;
    Self::vector<Self::string> tiers({"S_tier", "A_tier", "B_tier", "C_tier", "D_tier"});
    constexpr const char dict_prefix[] = "dict.dat";

    for (const auto &tier : tiers) {
        for (size_t num = 0;; num++) {
            Self::string dir_path = index_location_path + tier + "/" + Self::to_string(num) + "/";
            DIR *dir = opendir(dir_path.cstr());
            if (!dir) {
                break;
            }

            if (high_chunk_map.size() < 4) {
                high_chunk_map[Self::string(dir_path.cstr())] =
                    Self::SharedPtr<IndexChunkView>::make(dir_path);
            }

            struct dirent *entry;
            while ((entry = readdir(dir)) != nullptr) {
                if (entry->d_name[0] == '.') {
                    continue;
                }
                if (strncmp(entry->d_name, dict_prefix, sizeof(dict_prefix) - 1) == 0) {
                    paths.pushBack(dir_path);
                    break;
                }
            }

            closedir(dir);
        }
    }

    SPDLOG_INFO("[main] discovered {} index chunk files", paths.size());

    return paths;
}

Self::vector<SearchQuery> parse_query_items(Self::string search_query) {
    Self::vector<SearchQuery> query_items;
    size_t pos = 0;

    while (pos < search_query.size()) {
        size_t token_end = search_query.find('&', pos);
        if (token_end == Self::string::npos) {
            token_end = search_query.size();
        }

        size_t equal_pos = search_query.find('=', pos);
        if (equal_pos != Self::string::npos && equal_pos < token_end) {
            SearchQuery item;
            item.key = search_query.substr(pos, equal_pos - pos);
            item.value = search_query.substr(equal_pos + 1, token_end - (equal_pos + 1));
            query_items.pushBack(std::move(item));
        }

        pos = token_end;
        if (pos < search_query.size() && search_query[pos] == '&') {
            ++pos;
        }
    }

    return query_items;
}

std::optional<Self::string> decode_query_value(const Self::vector<SearchQuery> &query_items,
                                               const char *key) {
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

Self::string build_response_body(const size_t total_matches,
                                 Self::vector<Self::UniquePtr<RankedDocument>> &&results) {
    std::ostringstream body_stream;
    body_stream << "total_matches: " << total_matches << "\n";
    body_stream << "ranked_results:\n";

    if (results.empty()) {
        body_stream << "(no matches)\n";
    } else {
        const size_t max_results = std::min<size_t>(results.size(), 50);
        for (size_t rank = 0; rank < max_results; ++rank) {
            body_stream << (rank + 1) << ". " << results[rank]->url
                        << " | score=" << results[rank]->score;
            if (!results[rank]->description.empty()) {
                body_stream << " | desc=";
                for (size_t j = 0; j < results[rank]->description.size(); ++j) {
                    if (j > 0)
                        body_stream << " ";
                    body_stream << results[rank]->description[j];
                }
            }
            body_stream << "\n";
        }
    }

    const auto body_std = body_stream.str();
    return Self::string(body_std.c_str());
}

int HexLiteralCharacter(char c) {
    int i;

    if ('0' <= c && c <= '9')
        i = c - '0';
    else if ('a' <= c && c <= 'f')
        i = c - 'a' + 10;
    else if ('A' <= c && c <= 'F')
        i = c - 'A' + 10;
    else
        i = -1;

    return i;
}

Self::string UnencodeUrlEncoding(const Self::string &path) {
    Self::string result;
    result.reserve(path.size());

    for (size_t index = 0; index < path.size(); ++index) {
        char c = path[index];
        if (c == '%' && index + 2 < path.size()) {
            int high = HexLiteralCharacter(path[index + 1]);
            int low = HexLiteralCharacter(path[index + 2]);

            if (high >= 0 && low >= 0) {
                result += (char)((high << 4) | low);
                index += 2;
                continue;
            }
        }

        result += c;
    }

    return result;
}

bool SafePath(const char *path) {
    if (*path != '/')
        return false;

    Self::string pathStr(path);

    if (pathStr.find("..") != Self::string::npos) {
        return false;
    }

    return true;
}

void sendall(int sock, Self::string &msg) {
    size_t numSent = 0;
    while (numSent < msg.size()) {
        ssize_t res = send(sock, msg.data() + numSent, msg.size() - numSent, 0);
        if (res <= 0) {
            throw;
        }
        numSent += res;
    }
}

bool parse_endpoint(const Self::string &endpoint, Self::string &host, Self::string &port) {
    const auto colon = endpoint.rfind(':');
    if (colon == Self::string::npos || colon == 0 || colon + 1 >= endpoint.size()) {
        return false;
    }

    host = endpoint.substr(0, colon);
    port = endpoint.substr(colon + 1);
    return true;
}

Self::string url_encode_query_value(const Self::string &value) {
    static const char hex[] = "0123456789ABCDEF";
    Self::string encoded;
    for (size_t i = 0; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            encoded.pushBack(static_cast<char>(c));
            continue;
        }
        if (c == ' ') {
            encoded.pushBack('+');
            continue;
        }
        encoded.pushBack('%');
        encoded.pushBack(hex[(c >> 4) & 0x0F]);
        encoded.pushBack(hex[c & 0x0F]);
    }
    return encoded;
}

void send_http_ok_response(int talk_socket, const Self::string &body) {
    Self::string response;
    response += "HTTP/1.1 200 OK\r\n";
    response += "Content-Type: text/plain\r\n";
    response += "Content-Length: ";
    response += Self::to_string(body.size());
    response += "\r\n";
    response += "Access-Control-Allow-Origin: *\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;
    sendall(talk_socket, response);
    SPDLOG_INFO("[main] response sent bytes={}", response.size());
}

void send_http_json_response(int talk_socket, const Self::string &body) {
    Self::string response;
    response += "HTTP/1.1 200 OK\r\n";
    response += "Content-Type: application/json\r\n";
    response += "Content-Length: ";
    response += Self::to_string(body.size());
    response += "\r\n";
    response += "Access-Control-Allow-Origin: *\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;
    sendall(talk_socket, response);
    SPDLOG_INFO("[main] json response sent bytes={}", response.size());
}

void send_http_error_response(int talk_socket, int status_code, const char *reason,
                              const Self::string &message) {
    Self::string response;
    response += "HTTP/1.1 ";
    response += Self::to_string(status_code);
    response += " ";
    response += Self::string(reason);
    response += "\r\n";
    response += "Content-Type: text/plain\r\n";
    response += "Content-Length: ";
    response += Self::to_string(message.size());
    response += "\r\n";
    response += "Connection: close\r\n\r\n";
    response += message;
    sendall(talk_socket, response);
}

bool parse_internal_body(const Self::string &body, size_t &total_matches,
                         Self::vector<RemoteRankedResult> &results) {
    total_matches = 0;
    results.clear();

    const Self::string total_prefix = "total_matches:";
    const Self::string result_prefix = "result:";
    bool saw_total = false;
    size_t line_start = 0;

    while (line_start < body.size()) {
        size_t line_end = body.find('\n', line_start);
        if (line_end == Self::string::npos) {
            line_end = body.size();
        }

        Self::string line = body.substr(line_start, line_end - line_start);
        if (!line.empty() && line[line.size() - 1] == '\r') {
            line.popBack();
        }

        if (line.find(total_prefix) == 0) {
            const Self::string count_text = line.substr(total_prefix.size());
            total_matches = static_cast<size_t>(std::strtoull(count_text.cstr(), nullptr, 10));
            saw_total = true;
        } else if (line.find(result_prefix) == 0) {
            const auto tab_pos = line.find('\t');
            if (tab_pos != Self::string::npos && tab_pos >= result_prefix.size()) {
                const Self::string score_text =
                    line.substr(result_prefix.size(), tab_pos - result_prefix.size());
                const uint32_t score =
                    static_cast<uint32_t>(std::strtoul(score_text.cstr(), nullptr, 10));
                const Self::string remainder = line.substr(tab_pos + 1);

                RemoteRankedResult parsed;
                parsed.score = score;

                const auto first_tab = remainder.find('\t');
                if (first_tab != Self::string::npos) {
                    parsed.url = remainder.substr(0, first_tab);
                    const Self::string title_and_desc = remainder.substr(first_tab + 1);
                    const auto second_tab = title_and_desc.find('\t');
                    if (second_tab != Self::string::npos) {
                        parsed.title = title_and_desc.substr(0, second_tab);
                        parsed.description = title_and_desc.substr(second_tab + 1);
                    } else {
                        parsed.title = title_and_desc;
                    }
                } else {
                    parsed.url = remainder;
                }
                results.pushBack(std::move(parsed));
            }
        }

        if (line_end == body.size()) {
            break;
        }
        line_start = line_end + 1;
    }

    return saw_total;
}

Self::string build_internal_response_body(size_t total_matches,
                                          const Self::vector<RemoteRankedResult> &results,
                                          size_t top_k) {
    Self::string body;
    body += "total_matches:";
    body += Self::to_string(total_matches);
    body += "\n";

    const size_t limit = std::min(top_k, results.size());
    for (size_t i = 0; i < limit; ++i) {
        body += "result:";
        body += Self::to_string(results[i].score);
        body += "\t";
        body += results[i].url;
        body += "\t";
        body += results[i].title;
        body += "\t";
        body += results[i].description;
        body += "\n";
    }

    return body;
}

Self::string build_external_response_body(size_t total_matches,
                                          const Self::vector<RemoteRankedResult> &results,
                                          size_t top_k) {
    Self::string body;
    body += "{\"total_matches\":";
    body += Self::to_string(total_matches);
    body += ",\"results\":[";

    const size_t max_results = std::min(top_k, results.size());
    for (size_t rank = 0; rank < max_results; ++rank) {
        if (rank > 0)
            body += ",";
        const Self::string formatted_title = title_case(results[rank].title);
        const Self::string formatted_description = capitalize_sentence(results[rank].description);

        body += "{\"url\":\"";
        // JSON-escape url, title, desc
        for (size_t i = 0; i < results[rank].url.size(); ++i) {
            char c = results[rank].url[i];
            if (c == '"')
                body += "\\\"";
            else if (c == '\\')
                body += "\\\\";
            else
                body.pushBack(c);
        }
        body += "\",\"title\":\"";
        for (size_t i = 0; i < formatted_title.size(); ++i) {
            char c = formatted_title[i];
            if (c == '"')
                body += "\\\"";
            else if (c == '\\')
                body += "\\\\";
            else
                body.pushBack(c);
        }
        body += "\",\"description\":\"";
        for (size_t i = 0; i < formatted_description.size(); ++i) {
            char c = formatted_description[i];
            if (c == '"')
                body += "\\\"";
            else if (c == '\\')
                body += "\\\\";
            else
                body.pushBack(c);
        }
        body += "\"}";
    }

    body += "]}";
    return body;
}

void print_cli_results(size_t total_matches, const Self::vector<RemoteRankedResult> &results,
                       size_t top_k) {
    std::cout << "Total Matches: " << results.size() << "\n";
    std::cout << "Ranked Results:\n";

    if (results.empty()) {
        std::cout << "(no matches)\n";
        return;
    }

    const size_t limit = std::min(top_k, results.size());
    for (size_t i = 0; i < limit; ++i) {
        std::cout << (i + 1) << ". " << results[i].url.cstr() << std::endl
                  << "Score = " << results[i].score << std::endl;
        if (!results[i].title.empty()) {
            std::cout << "Title = " << results[i].title.cstr();
        }
        std::cout << "\n\n";
    }
}

void execute_distributed_query(const Self::string &query, size_t requested_k, size_t &total_matches,
                               Self::vector<RemoteRankedResult> &merged) {
    SPDLOG_INFO("[coordinator] fanout query='{}' shard_count={} top_k={}", query.cstr(),
                shard_endpoints.size(), requested_k);

    Self::vector<ShardTask> tasks;
    tasks.reserve(shard_endpoints.size());
    for (size_t i = 0; i < shard_endpoints.size(); ++i) {
        ShardTask task;
        task.endpoint = shard_endpoints[i];
        task.query = query;
        task.shard_index = i;
        task.top_k = requested_k;
        tasks.pushBack(std::move(task));
    }

    Self::vector<pthread_t> shard_threads(tasks.size());
    for (size_t i = 0; i < tasks.size(); ++i) {
        pthread_create(&shard_threads[i], nullptr, shard_task_thread, &tasks[i]);
    }
    for (size_t i = 0; i < tasks.size(); ++i) {
        pthread_join(shard_threads[i], nullptr);
    }

    total_matches = 0;
    merged.clear();
    size_t successful_shards = 0;
    for (const auto &task : tasks) {
        if (!task.ok) {
            continue;
        }
        successful_shards++;
        total_matches += task.total_matches;
        for (const auto &result : task.results) {
            merged.pushBack(result);
        }
    }

    if (successful_shards == 0) {
        SPDLOG_WARN("[coordinator] all shard requests failed");
    }

    std::sort(
        merged.begin(), merged.end(),
        [](const RemoteRankedResult &a, const RemoteRankedResult &b) { return a.score > b.score; });
}