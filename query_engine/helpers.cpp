#include "helpers.h"
#include "StringLib.h"
#include "workers.h"
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <spdlog/spdlog.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define MIME_SIZE 66

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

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

// TODO: Directory structure of index changed so this needs to be updated \/
// Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory) {
//     Self::vector<Self::string> paths;

//     constexpr const char chunk_prefix[] = "index_chunk";
//     const Self::string dir_path = root_directory + "/storage/working/index";
//     SPDLOG_INFO("[main] scanning index directory={} for chunk files", dir_path.cstr());

//     DIR *dir = opendir(dir_path.cstr());
//     if (!dir) {
//         SPDLOG_INFO("[main] unable to open index directory={} errno={} err='{}'",
//         dir_path.cstr(),
//                     errno, strerror(errno));
//         SPDLOG_INFO("[main] discovered {} index chunk files", paths.size());
//         return paths;
//     }

//     struct dirent *entry;
//     while ((entry = readdir(dir)) != nullptr) {
//         if (entry->d_name[0] == '.') {
//             continue;
//         }

//         if (strncmp(entry->d_name, chunk_prefix, sizeof(chunk_prefix) - 1) != 0) {
//             continue;
//         }

//         Self::string full_path = dir_path + "/" + entry->d_name;

//         struct stat st;
//         if (stat(full_path.cstr(), &st) != 0 || !S_ISREG(st.st_mode)) {
//             continue;
//         }

//         const int fd = open(full_path.cstr(), O_RDONLY);
//         if (fd < 0) {
//             continue;
//         }

//         uint32_t magic = 0;
//         const auto bytes_read = read(fd, &magic, sizeof(magic));
//         close(fd);

//         if (bytes_read == static_cast<ssize_t>(sizeof(magic)) && magic == INDEX_CHUNK_MAGIC) {
//             paths.pushBack(std::move(full_path));
//             SPDLOG_INFO("[main] accepted index chunk file={}", paths[paths.size() - 1].cstr());
//         }
//     }

//     closedir(dir);

//     SPDLOG_INFO("[main] discovered {} index chunk files", paths.size());

//     return paths;
// }

// This is mostly just a temporary solution so I can test
// TODO: should probably make this more robust
Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory) {
    Self::vector<Self::string> paths;
    Self::vector<Self::string> tiers({"S_tier", "A_tier", "B_tier", "C_tier", "D_tier"});

    for (const auto &tier : tiers) {
        for (size_t num = 0;; num++) {
            // I'm guessing we're not supposed to use std::to_string but who knows
            Self::string dir_path =
                root_directory + "/storage/working/index/" + tier + "/" + std::to_string(num) + "/";
            SPDLOG_INFO("[main] scanning index directory={} for chunk files", dir_path.cstr());
            DIR *dir = opendir(dir_path.cstr());
            if (!dir) {
                SPDLOG_INFO("[main] unable to open index directory={} errno={} err='{}'",
                            dir_path.cstr(), errno, strerror(errno));
                break;
            }

            struct dirent *entry;
            while ((entry = readdir(dir)) != nullptr) {
                if (entry->d_name[0] == '.') {
                    continue;
                }

                if (strcmp(entry->d_name, "dict.dat") != 0) {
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

Self::string build_response_body(const Self::string &query, const size_t total_matches,
                                 Self::vector<Self::UniquePtr<RankedDocument>> &&results) {
    std::ostringstream body_stream;
    body_stream << "query: " << query.cstr() << "\n";
    body_stream << "total_matches: " << total_matches << "\n";
    body_stream << "ranked_results:\n";

    if (results.empty()) {
        body_stream << "(no matches)\n";
    } else {
        const size_t max_results = std::min<size_t>(results.size(), 50);
        for (size_t rank = 0; rank < max_results; ++rank) {
            body_stream << (rank + 1) << ". " << results[rank]->url
                        << " | score=" << results[rank]->score << "\n";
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