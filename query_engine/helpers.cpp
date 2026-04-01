#include "helpers.h"
#include "StringLib.h"
#include <cstddef>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>

#define MIME_SIZE 66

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