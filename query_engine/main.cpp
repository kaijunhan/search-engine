#include "ConstraintSolver.h"
#include "QueryCompiler.h"
#include "StringLib.h"
#include "VectorLib.h"
#include "index_views.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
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

using std::cerr;
using std::endl;
using std::to_string;

Self::vector<Self::string> index_locations;

// curl -v "http://127.0.0.1:8080/search?q=cat+bird"
//TODO: Deploy on a cloud

#define MIME_SIZE 66

struct SearchQuery {
    Self::string key;
    Self::string value;
};

struct ChunkSearchTask {
    Self::string chunk_path;
    size_t matched_docs = 0;
    bool success = false;
    Self::string query;
    std::vector<Self::UniquePtr<PageObject>> matches;

    ChunkSearchTask() = default;
    ChunkSearchTask(ChunkSearchTask&&) noexcept = default;
    ChunkSearchTask& operator=(ChunkSearchTask&&) noexcept = default;
    ChunkSearchTask(const ChunkSearchTask&) = delete;
    ChunkSearchTask& operator=(const ChunkSearchTask&) = delete;
};

struct RankedDocument {
    Self::string url;
    float static_score = 0.0f;
};

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

char *RootDirectory;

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

std::vector<Self::string> get_index_chunk_files() {
    std::vector<Self::string> paths;

    auto is_directory = [](const Self::string &path) {
        struct stat st;
        return stat(path.cstr(), &st) == 0 && S_ISDIR(st.st_mode);
    };

    std::vector<Self::string> storage_roots = {
        Self::string(RootDirectory) + "/storage",
        Self::string(RootDirectory) + "/../storage",
    };

    std::vector<Self::string> directories;

    for (const Self::string &storage_root : storage_roots) {
        Self::string working_folder = storage_root + "/working";

        if (!is_directory(working_folder)) {
            continue;
        }

        std::vector<Self::string> tier_folders = {
            working_folder + "/A_tier",
            working_folder + "/B_tier",
            working_folder + "/C_tier",
            working_folder + "/D_tier",
            working_folder + "/S_tier", 
        };

        for (const auto &tier_folder : tier_folders) {
            if (is_directory(tier_folder)) {
                directories.push_back(tier_folder);
            }
        }
    }

    for (const auto &dir_path : directories) {
        DIR *dir = opendir(dir_path.cstr());
        if (!dir) {
            continue;
        }

        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (entry->d_name[0] == '.') {
                continue;
            }

            if (strncmp(entry->d_name, "chunk_", 6) != 0) {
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
                paths.push_back(std::move(full_path));
            }
            fclose(f);
        }

        closedir(dir);
    }

    return paths;
}

void *worker_thread(void *arg) {
    auto *task = reinterpret_cast<ChunkSearchTask *>(arg);
    if (!task)
        return nullptr;

    SPDLOG_INFO("[worker] starting chunk={} query='{}'", task->chunk_path.cstr(),
                task->query.cstr());

    ConstraintSolver constraint_solver(task->query, task->chunk_path);
    if (!constraint_solver.isValid()) {
        SPDLOG_INFO("[worker] invalid query/chunk for chunk={}", task->chunk_path.cstr());
        task->success = false;
        return nullptr;
    }
    size_t local_match_count = 0;
    while (std::optional<UniquePtr<PageObject>> matching_document = constraint_solver.getNextDocument()) {
        local_match_count++;
        task->matches.push_back(std::move(matching_document.value()));
    }

    task->matched_docs = local_match_count;
    task->success = true;
    SPDLOG_INFO("[worker] finished chunk={} matched_docs={}", task->chunk_path.cstr(),
                task->matched_docs);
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

        for (size_t i = 0; i < query_items.size(); ++i) {
            if (query_items[i].key == "q") {

                Self::string value(std::move(query_items[i].value));

                // Decode query: '+' => space, then percent-decoding
                for (size_t j = 0; j < value.size(); ++j) {
                    if (value[j] == '+') {
                        value[j] = ' ';
                    }
                }

                Self::string query = UnencodeUrlEncoding(value.substr(0));

                SPDLOG_INFO("[main] decoded query='{}'", query.cstr());

                std::vector<Self::string> index_chunk_files = get_index_chunk_files();
                SPDLOG_INFO("[main] chunk files found={}", index_chunk_files.size());

                std::vector<ChunkSearchTask> thread_args;
                thread_args.reserve(index_chunk_files.size());

                for (const Self::string &chunk_path : index_chunk_files) {
                    ChunkSearchTask task;
                    task.chunk_path = chunk_path;
                    task.query = query;
                    thread_args.push_back(std::move(task));
                }

                std::vector<pthread_t> threads(thread_args.size());
                for (size_t chunk_idx = 0; chunk_idx < thread_args.size(); ++chunk_idx) {
                    SPDLOG_INFO("[main] launching worker {} chunk={}", chunk_idx,
                                thread_args[chunk_idx].chunk_path.cstr());
                    pthread_create(&threads[chunk_idx], nullptr, worker_thread,
                                   &thread_args[chunk_idx]);
                }

                for (size_t chunk_idx = 0; chunk_idx < threads.size(); ++chunk_idx) {
                    pthread_join(threads[chunk_idx], nullptr);
                    SPDLOG_INFO("[main] joined worker {}", chunk_idx);
                }

                //TODO: only using static score, need to use dynamic scoring
                size_t successful_tasks = 0;
                size_t total_matches = 0;
                std::vector<RankedDocument> ranked_documents;
                for (const auto &task : thread_args) {
                    if (task.success) {
                        successful_tasks++;
                        total_matches += task.matched_docs;
                        for (const auto &doc : task.matches) {
                            RankedDocument ranked;
                            ranked.url = doc->getLink();
                            ranked.static_score = doc->get_static_score();
                            ranked_documents.push_back(std::move(ranked));
                        }
                    }
                }

                SPDLOG_INFO("[main] workers done success={}/{} total_matches={}", successful_tasks,
                            thread_args.size(), total_matches);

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
                                    << " | static=" << ranked_documents[rank].static_score
                                    << "\n";
                    }
                }

                const std::string body_std = body_stream.str();
                Self::string body(body_std.c_str());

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

    if (argc != 3) {
        cerr << "Usage:  " << argv[0] << " port rootdirectory" << endl;
        return 1;
    }

    int port = atoi(argv[1]);
    RootDirectory = argv[2];

    char *r = RootDirectory;
    if (*r) {
        do
            r++;
        while (*r);
        r--;
        if (*r == '/')
            *r = 0;
    }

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
        return 1;
    }

    bind(listenSocket, reinterpret_cast<sockaddr *>(&listenAddress), sizeof(listenAddress));

    int result = listen(listenSocket, SOMAXCONN);
    if (result < 0) {
        return 1;
    }

    while (true) {
        SPDLOG_INFO("[main] listening for incoming requests on port {}", port);
        talkSocket = accept(listenSocket, NULL, NULL);
        SPDLOG_INFO("[main] request received on socket {}", talkSocket);

        int *arg_socket = new int;
        *arg_socket = talkSocket;

        pthread_t worker_thread;
        pthread_create(&worker_thread, NULL, handle_request, arg_socket);
        pthread_detach(worker_thread);
    }

    close(listenSocket);
}


// For testing purposes; delete later
// int main(){
//     Self::string query = "+(cat OR \"red fox\") AND -(dog || wolf) bird \"polar bear\"";
//     Self::string chunk_loc = "./storage/working/index/index_chunk000.dat";
//     ConstraintSolver cs(query, chunk_loc);
// }