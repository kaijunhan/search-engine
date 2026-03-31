#include "ConstraintSolver.h"
#include "QueryCompiler.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "index_views.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cxxopts.hpp>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <semaphore.h>
#include <spdlog/spdlog.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>
#include "ranker.h"

using std::endl;
using std::to_string;

Self::vector<Self::string> index_locations;

// curl -v "http://127.0.0.1:8080/search?q=cat+bird"
// TODO: Deploy on a cloud

#define MIME_SIZE 66

struct SearchQuery {
    Self::string key;
    Self::string value;
};

// struct ChunkSearchTask {
//     Self::string chunk_path;
//     size_t matched_docs = 0;
//     bool success = false;
//     Self::string query;
//     Self::vector<Self::UniquePtr<PageObject>> matches;

//     ChunkSearchTask() = default;
//     ChunkSearchTask(ChunkSearchTask &&) noexcept = default;
//     ChunkSearchTask &operator=(ChunkSearchTask &&) noexcept = default;
//     ChunkSearchTask(const ChunkSearchTask &) = delete;
//     ChunkSearchTask &operator=(const ChunkSearchTask &) = delete;
// };

struct RankedDocument {
    Self::string url;
    float static_score = 0.0f;
};

struct SharedState {
    const Self::string *query = nullptr;
    const Self::vector<Self::string> *chunk_paths = nullptr;
    std::atomic<size_t> next_chunk_idx{0};
    pthread_mutex_t result_mutex = PTHREAD_MUTEX_INITIALIZER;
    size_t successful_tasks = 0;
    size_t total_matches = 0;
    Self::vector<RankedDocument> ranked_documents;
};

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

Self::string RootDirectory;

//  Multipurpose Internet Mail Extensions (MIME) types

struct MimetypeMap {
    const char *Extension, *Mimetype;
};

const MimetypeMap MimeTable[] = {
    // List of some of the most common MIME types in sorted order.
    // https://developer.mozilla.org/en-US/docs/Web/HTTP/Basics_of_HTTP/MIME_types/Complete_list_of_MIME_types
    ".3g2",   "video/3gpp2",
    ".3gp",   "video/3gpp",
    ".7z",    "application/x-7z-compressed",
    ".aac",   "audio/aac",
    ".abw",   "application/x-abiword",
    ".arc",   "application/octet-stream",
    ".avi",   "video/x-msvideo",
    ".azw",   "application/vnd.amazon.ebook",
    ".bin",   "application/octet-stream",
    ".bz",    "application/x-bzip",
    ".bz2",   "application/x-bzip2",
    ".csh",   "application/x-csh",
    ".css",   "text/css",
    ".csv",   "text/csv",
    ".doc",   "application/msword",
    ".docx",  "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    ".eot",   "application/vnd.ms-fontobject",
    ".epub",  "application/epub+zip",
    ".gif",   "image/gif",
    ".htm",   "text/html",
    ".html",  "text/html",
    ".ico",   "image/x-icon",
    ".ics",   "text/calendar",
    ".jar",   "application/java-archive",
    ".jpeg",  "image/jpeg",
    ".jpg",   "image/jpeg",
    ".js",    "application/javascript",
    ".json",  "application/json",
    ".mid",   "audio/midi",
    ".midi",  "audio/midi",
    ".mpeg",  "video/mpeg",
    ".mpkg",  "application/vnd.apple.installer+xml",
    ".odp",   "application/vnd.oasis.opendocument.presentation",
    ".ods",   "application/vnd.oasis.opendocument.spreadsheet",
    ".odt",   "application/vnd.oasis.opendocument.text",
    ".oga",   "audio/ogg",
    ".ogv",   "video/ogg",
    ".ogx",   "application/ogg",
    ".otf",   "font/otf",
    ".pdf",   "application/pdf",
    ".png",   "image/png",
    ".ppt",   "application/vnd.ms-powerpoint",
    ".pptx",  "application/vnd.openxmlformats-officedocument.presentationml.presentation",
    ".rar",   "application/x-rar-compressed",
    ".rtf",   "application/rtf",
    ".sh",    "application/x-sh",
    ".svg",   "image/svg+xml",
    ".swf",   "application/x-shockwave-flash",
    ".tar",   "application/x-tar",
    ".tif",   "image/tiff",
    ".tiff",  "image/tiff",
    ".ts",    "application/typescript",
    ".ttf",   "font/ttf",
    ".vsd",   "application/vnd.visio",
    ".wav",   "audio/x-wav",
    ".weba",  "audio/webm",
    ".webm",  "video/webm",
    ".webp",  "image/webp",
    ".woff",  "font/woff",
    ".woff2", "font/woff2",
    ".xhtml", "application/xhtml+xml",
    ".xls",   "application/vnd.ms-excel",
    ".xlsx",  "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    ".xml",   "application/xml",
    ".xul",   "application/vnd.mozilla.xul+xml",
    ".zip",   "application/zip"};

// TODO: Do we need Mimetype? I don't think so
const char *Mimetype(const Self::string filename) {
    // Return the Mimetype associated with any extension on the filename.

    auto pos = filename.rfind('.');
    const char *ext = filename.substr(pos).cstr();

    // binary search
    size_t left = 0;
    size_t right = MIME_SIZE;

    while (left <= right) {
        size_t mid = (right + left) >> 1;

        int comp = strcmp(ext, MimeTable[mid].Extension);

        if (comp > 0) {
            left = mid + 1;
        } else if (comp < 0) {
            right = mid - 1;
        } else {
            return MimeTable[mid].Mimetype;
        }
    }

    return "application/octet-stream";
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

off_t FileSize(int f) {
    // Return -1 for directories.

    struct stat fileInfo;
    fstat(f, &fileInfo);
    if ((fileInfo.st_mode & S_IFMT) == S_IFDIR)
        return -1;
    return fileInfo.st_size;
}

void AccessDenied(int talkSocket) {
    const char accessDenied[] = "HTTP/1.1 403 Access Denied\r\n"
                                "Content-Length: 0\r\n"
                                "Connection: close\r\n\r\n";

    send(talkSocket, accessDenied, sizeof(accessDenied) - 1, 0);
}

void FileNotFound(int talkSocket) {
    const char fileNotFound[] = "HTTP/1.1 404 Not Found\r\n"
                                "Content-Length: 0\r\n"
                                "Connection: close\r\n\r\n";

    send(talkSocket, fileNotFound, sizeof(fileNotFound) - 1, 0);
}

// helper function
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

Self::vector<Self::string> get_index_chunk_files() {
    Self::vector<Self::string> paths;

    auto is_directory = [](const Self::string &path) {
        struct stat st;
        return stat(path.cstr(), &st) == 0 && S_ISDIR(st.st_mode);
    };

    Self::vector<Self::string> directories = {RootDirectory + "/storage/working/index"};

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
    if (!state || !state->query || !state->chunk_paths)
        return nullptr;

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

        size_t local_match_count = 0;
        Self::vector<RankedDocument> local_ranked_documents;
        while (std::optional<UniquePtr<PageObject>> matching_document = constraint_solver.getNextDocument()) {
            local_match_count++;

            RankedDocument ranked;
            ranked.url = matching_document.value()->getLink();
            ranked.static_score = matching_document.value()->get_static_score();
            local_ranked_documents.pushBack(std::move(ranked));
        }

        pthread_mutex_lock(&state->result_mutex);
        state->successful_tasks++;
        state->total_matches += local_match_count;
        for (auto &ranked : local_ranked_documents) {
            state->ranked_documents.pushBack(std::move(ranked));
        }
        pthread_mutex_unlock(&state->result_mutex);

        SPDLOG_INFO("[worker] finished chunk={} matched_docs={}", chunk_path.cstr(), local_match_count);
    }

    return nullptr;
}

void *handle_request(void *talkSocket) {
    int *temp_socket = reinterpret_cast<int *>(talkSocket);
    int talkSocketId = *temp_socket;
    delete temp_socket;

    SPDLOG_INFO("[main] accepted socket={}", talkSocketId);

    Self::string request_header;
    char buf;
    Self::string bufStr;
    while (!(request_header.size() >= 2 && (request_header[request_header.size() - 2] == '\r' &&
                                            request_header[request_header.size() - 1] == '\n'))) {

        recv(talkSocketId, &buf, 1, MSG_WAITALL);
        request_header.pushBack(buf);
    }

    SPDLOG_INFO("[main] request line='{}'", request_header.cstr());

    /*
    Example for how a GET request from a browser would look like

    GET
    /search?client=firefox-b-1-d&q=how+to+check+get+requests+sent+by+your+browser+that+have+%26+in+them
    HTTP/2 Host: www.google.com User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:148.0)
    Gecko/20100101 Firefox/148.0
    */

    Self::string action = request_header.substr(0, request_header.find(" "));
    Self::string remaining_str = request_header.substr(request_header.find(" ") + 1);
    remaining_str = remaining_str.substr(0, remaining_str.find_first_of(" \r\n"));

    Self::string path = remaining_str.substr(0, remaining_str.find("?"));
    Self::string search_query = remaining_str.substr(remaining_str.find("?") + 1);

    SPDLOG_INFO("[main] parsed action={} path={} raw_query='{}'", action.cstr(), path.cstr(),
                search_query.cstr());

    Self::vector<SearchQuery> query_items;
    size_t key_delimiter = search_query.find('=');

    while (key_delimiter != Self::string::npos) {

        SearchQuery item;
        item.key = search_query.substr(0, search_query.find('='));
        size_t end = search_query.find_first_of(" &\r\n");
        item.value = search_query.substr(search_query.find('=') + 1, end);
        query_items.emplaceBack(item);

        if (end == Self::string::npos)
            break;

        search_query = search_query.substr(end + 1);
        key_delimiter = search_query.find('=');
    }

    SPDLOG_INFO("[main] parsed query_items={}", query_items.size());

    if (action == "GET" && SafePath(path.cstr())) {
        SPDLOG_INFO("[main] valid GET path");
        bool handled_query = false;

        for (size_t i = 0; i < query_items.size(); ++i) {
            if (query_items[i].key == "q") {
                handled_query = true;

                Self::string value(std::move(query_items[i].value));

                // Decode query: '+' => space, then percent-decoding
                for (size_t j = 0; j < value.size(); ++j) {
                    if (value[j] == '+') {
                        value[j] = ' ';
                    }
                }

                Self::string query = UnencodeUrlEncoding(value.substr(0));

                SPDLOG_INFO("[main] decoded query='{}'", query.cstr());

                SharedState request_state;
                request_state.query = &query;
                request_state.chunk_paths = &index_locations;

                constexpr size_t num_worker_threads = 8;
                const size_t worker_count = std::min(num_worker_threads, index_locations.size());
                Self::vector<pthread_t> threads(worker_count);

                for (size_t worker_idx = 0; worker_idx < worker_count; ++worker_idx) {
                    pthread_create(&threads[worker_idx], nullptr, worker_thread, &request_state);
                }

                for (size_t worker_idx = 0; worker_idx < worker_count; ++worker_idx) {
                    pthread_join(threads[worker_idx], nullptr);
                }

                // TODO: only using static score, need to use dynamic scoring
                size_t successful_tasks = request_state.successful_tasks;
                size_t total_matches = request_state.total_matches;
                Self::vector<RankedDocument> ranked_documents(std::move(request_state.ranked_documents));

                SPDLOG_INFO("[main] workers done success={}/{} total_matches={}", successful_tasks, index_locations.size(), total_matches);

                std::sort(ranked_documents.begin(), ranked_documents.end(),
                          [](const RankedDocument &a, const RankedDocument &b) {
                              if (a.static_score != b.static_score) {
                                  return a.static_score > b.static_score;
                              }
                              return a.url < b.url;
                          });

                std::ostringstream body_stream;
                body_stream << "query: " << query.cstr() << "\n";
                body_stream << "total_matches: " << total_matches << "\n";
                body_stream << "ranked_results:\n";

                if (ranked_documents.empty()) {
                    body_stream << "(no matches)\n";
                } else {
                    const size_t max_results = std::min<size_t>(ranked_documents.size(), 50);
                    for (size_t rank = 0; rank < max_results; ++rank) {
                        body_stream << (rank + 1) << ". " << ranked_documents[rank].url.cstr()
                                    << " | static=" << ranked_documents[rank].static_score << "\n";
                    }
                }

                const Self::string body_std = body_stream.str();
                Self::string body(body_std.cstr());

                Self::string response;
                response += "HTTP/1.1 200 OK\r\n";
                response += "Content-Type: text/plain\r\n";
                response += "Content-Length: " + to_string(body.size()) + "\r\n";
                response += "Access-Control-Allow-Origin: *\r\n";
                response += "Connection: close\r\n\r\n";
                response += body;

                sendall(talkSocketId, response);
                SPDLOG_INFO("[main] response sent bytes={}", response.size());
                break;
            }
        }

        if (!handled_query) {
            SPDLOG_INFO("[main] GET request did not include 'q' parameter");
        }
    } else {
        SPDLOG_INFO("[main] rejected request action/path");
    }

    close(talkSocketId);
    SPDLOG_INFO("[main] closed socket={}", talkSocketId);
    return nullptr;
}

int main(int argc, char **argv) {
    spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
    spdlog::set_level(spdlog::level::debug);

    cxxopts::Options options("QueryEngine", "Serves search queries over HTTP");

    options.add_options()
        ("h,help", "Print help")
        ("p,port", "Port to listen on", cxxopts::value<int>())
        ("r,rootdirectory", "Project root directory", cxxopts::value<std::string>());
    // clang-format on
    auto parsed_options = options.parse(argc, argv);
    if (parsed_options["help"].as<bool>()) {
        std::cout << options.help() << endl;
        return 0;
    }

    const auto port = parsed_options["port"].as<int>();
    RootDirectory = Self::string(parsed_options["rootdirectory"].as<std::string>().c_str());

    if (!RootDirectory.empty() && RootDirectory[RootDirectory.size() - 1] == '/') {
        RootDirectory.popBack();
    }

    SPDLOG_INFO("[main] startup configuration port={} rootdirectory={}", port,
                RootDirectory.cstr());

    index_locations = get_index_chunk_files();
    SPDLOG_INFO("[main] chunk files loaded at startup={}", index_locations.size());

    /*
    TODO: Initialize index_locations global var with values passed
    from command line.
    */

    int listenSocket, talkSocket;

    struct sockaddr_in listenAddress, talkAddress;
    memset(&listenAddress, 0, sizeof(listenAddress));
    memset(&talkAddress, 0, sizeof(talkAddress));

    listenAddress.sin_family = AF_INET;

    listenAddress.sin_port = htons(port);

    listenAddress.sin_addr.s_addr = htonl(INADDR_ANY);

    listenSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocket < 0) {
        SPDLOG_INFO("[main] socket() failed errno={} err='{}'", errno, strerror(errno));
        return 1;
    }

    int bind_result = bind(listenSocket, reinterpret_cast<sockaddr *>(&listenAddress), sizeof(listenAddress));
    if (bind_result < 0) {
        SPDLOG_INFO("[main] bind() failed port={} errno={} err='{}'", port, errno, strerror(errno));
        return 1;
    }

    int result = listen(listenSocket, SOMAXCONN);
    if (result < 0) {
        SPDLOG_INFO("[main] listen() failed errno={} err='{}'", errno, strerror(errno));
        return 1;
    }

    while (true) {
        SPDLOG_INFO("[main] listening for incoming requests on port {}", port);
        talkSocket = accept(listenSocket, NULL, NULL);
        if (talkSocket < 0) {
            SPDLOG_INFO("[main] accept() failed errno={} err='{}'", errno, strerror(errno));
            continue;
        }
        SPDLOG_INFO("[main] request received on socket {}", talkSocket);

        int *arg_socket = new int;
        *arg_socket = talkSocket;

        pthread_t worker_thread;
        pthread_create(&worker_thread, NULL, handle_request, arg_socket);
        pthread_detach(worker_thread);
    }

    close(listenSocket);
}