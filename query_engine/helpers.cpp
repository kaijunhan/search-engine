#include "helpers.h"
#include "StringLib.h"
#include "workers.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <dirent.h>
#include <sstream>
#include <unistd.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>
#include <sys/stat.h>

#define MIME_SIZE 66

static constexpr uint32_t INDEX_CHUNK_MAGIC = 0x0498EEC5;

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

Self::vector<SearchQuery> parse_query_items(Self::string search_query) {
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

Self::string build_response_body(const Self::string &query, const SharedState &request_state) {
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