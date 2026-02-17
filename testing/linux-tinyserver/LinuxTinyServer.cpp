// Linux tiny HTTP server.
// Nicole Hamilton  nham@umich.edu

// This variation of LinuxTinyServer supports a simple plugin interface
// to allow "magic paths" to be intercepted.  (But the autograder will
// not test this feature.)

// Usage:  LinuxTinyServer port rootdirectory

// Compile with g++ -pthread LinuxTinyServer.cpp -o LinuxTinyServer
// To run under WSL (Windows Subsystem for Linux), you may have to
// elevate with sudo if the bind fails.

// LinuxTinyServer does not look for default index.htm or similar
// files.  If it receives a GET request on a directory, it will refuse
// it, returning an HTTP 403 error, access denied.  This could be
// improved.

// It also does not support HTTP Connection: keep-alive requests and
// will close the socket at the end of each response.  This is a
// perf issue, forcing the client browser to reconnect for each
// request and a candidate for improvement.

#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netdb.h>
#include <pthread.h>
#include <semaphore.h>
#include <fcntl.h>
#include <iostream>
#include <string.h>
#include <string>
#include <cassert>
#include <fstream>

using namespace std;

#define MIME_SIZE 66

// The constructor for any plugin should set Plugin = this so that
// LinuxTinyServer knows it exists and can call it.

#include "Plugin.h"
PluginObject *Plugin = nullptr;

// Root directory for the website, taken from argv[ 2 ].
// (Yes, a global variable since it never changes.)

char *RootDirectory;

//  Multipurpose Internet Mail Extensions (MIME) types

struct MimetypeMap
{
    const char *Extension, *Mimetype;
};

const MimetypeMap MimeTable[] =
    {
        // List of some of the most common MIME types in sorted order.
        // https://developer.mozilla.org/en-US/docs/Web/HTTP/Basics_of_HTTP/MIME_types/Complete_list_of_MIME_types
        ".3g2", "video/3gpp2",
        ".3gp", "video/3gpp",
        ".7z", "application/x-7z-compressed",
        ".aac", "audio/aac",
        ".abw", "application/x-abiword",
        ".arc", "application/octet-stream",
        ".avi", "video/x-msvideo",
        ".azw", "application/vnd.amazon.ebook",
        ".bin", "application/octet-stream",
        ".bz", "application/x-bzip",
        ".bz2", "application/x-bzip2",
        ".csh", "application/x-csh",
        ".css", "text/css",
        ".csv", "text/csv",
        ".doc", "application/msword",
        ".docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
        ".eot", "application/vnd.ms-fontobject",
        ".epub", "application/epub+zip",
        ".gif", "image/gif",
        ".htm", "text/html",
        ".html", "text/html",
        ".ico", "image/x-icon",
        ".ics", "text/calendar",
        ".jar", "application/java-archive",
        ".jpeg", "image/jpeg",
        ".jpg", "image/jpeg",
        ".js", "application/javascript",
        ".json", "application/json",
        ".mid", "audio/midi",
        ".midi", "audio/midi",
        ".mpeg", "video/mpeg",
        ".mpkg", "application/vnd.apple.installer+xml",
        ".odp", "application/vnd.oasis.opendocument.presentation",
        ".ods", "application/vnd.oasis.opendocument.spreadsheet",
        ".odt", "application/vnd.oasis.opendocument.text",
        ".oga", "audio/ogg",
        ".ogv", "video/ogg",
        ".ogx", "application/ogg",
        ".otf", "font/otf",
        ".pdf", "application/pdf",
        ".png", "image/png",
        ".ppt", "application/vnd.ms-powerpoint",
        ".pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation",
        ".rar", "application/x-rar-compressed",
        ".rtf", "application/rtf",
        ".sh", "application/x-sh",
        ".svg", "image/svg+xml",
        ".swf", "application/x-shockwave-flash",
        ".tar", "application/x-tar",
        ".tif", "image/tiff",
        ".tiff", "image/tiff",
        ".ts", "application/typescript",
        ".ttf", "font/ttf",
        ".vsd", "application/vnd.visio",
        ".wav", "audio/x-wav",
        ".weba", "audio/webm",
        ".webm", "video/webm",
        ".webp", "image/webp",
        ".woff", "font/woff",
        ".woff2", "font/woff2",
        ".xhtml", "application/xhtml+xml",
        ".xls", "application/vnd.ms-excel",
        ".xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        ".xml", "application/xml",
        ".xul", "application/vnd.mozilla.xul+xml",
        ".zip", "application/zip"};

const char *Mimetype(const string filename)
{
    // Return the Mimetype associated with any extension on the filename.

    auto pos = filename.rfind('.');
    const char *ext = filename.substr(pos).c_str();

    // binary search
    size_t left = 0;
    size_t right = MIME_SIZE;

    while (left <= right)
    {
        size_t mid = (right + left) >> 1;

        int comp = strcmp(ext, MimeTable[mid].Extension);

        if (comp > 0)
        {
            left = mid + 1;
        }
        else if (comp < 0)
        {
            right = mid - 1;
        }
        else
        {
            return MimeTable[mid].Mimetype;
        }
    }

    // Anything not matched is an "octet-stream", treated as
    // an unknown binary, which browsers treat as a download.

    return "application/octet-stream";
}

int HexLiteralCharacter(char c)
{
    // If c contains the Ascii code for a hex character, return the
    // binary value; otherwise, -1.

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

string UnencodeUrlEncoding(string &path)
{
    // Unencode any %xx encodings of characters that can't be
    // passed in a URL.

    // (Unencoding can only shorten a string or leave it unchanged.
    // It never gets longer.)

    const char *start = path.c_str(), *from = start;
    string result;
    char c, d;

    while ((c = *from++) != 0)
        if (c == '%')
        {
            c = *from;
            if (c)
            {
                d = *++from;
                if (d)
                {
                    int i, j;
                    i = HexLiteralCharacter(c);
                    j = HexLiteralCharacter(d);
                    if (i >= 0 && j >= 0)
                    {
                        from++;
                        result += (char)(i << 4 | j);
                    }
                    else
                    {
                        // If the two characters following the %
                        // aren't both hex digits, treat as
                        // literal text.

                        result += '%';
                        from--;
                    }
                }
            }
        }
        else
            result += c;

    return result;
}

bool SafePath(const char *path)
{
    // Watch out for paths containing .. segments that
    // attempt to go higher than the root directory
    // for the website.

    // The path must start with a /.

    if (*path != '/')
        return false;

    // Return false for any path containing .. segments that
    // attempt to go higher than the root directory for the
    // website.

    string pathStr(path); //! can i make a string so i can just find the ..; or should i do a forloop *path and look for a ..
    if (pathStr.find("..") != string::npos)
    {
        return false;
    }

    return true;
}

off_t FileSize(int f)
{
    // Return -1 for directories.

    struct stat fileInfo;
    fstat(f, &fileInfo);
    if ((fileInfo.st_mode & S_IFMT) == S_IFDIR)
        return -1;
    return fileInfo.st_size;
}

void AccessDenied(int talkSocket)
{
    const char accessDenied[] = "HTTP/1.1 403 Access Denied\r\n"
                                "Content-Length: 0\r\n"
                                "Connection: close\r\n\r\n";

    cout << accessDenied;
    send(talkSocket, accessDenied, sizeof(accessDenied) - 1, 0);
}

void FileNotFound(int talkSocket)
{
    const char fileNotFound[] = "HTTP/1.1 404 Not Found\r\n"
                                "Content-Length: 0\r\n"
                                "Connection: close\r\n\r\n";

    cout << fileNotFound;
    send(talkSocket, fileNotFound, sizeof(fileNotFound) - 1, 0);
}

// helper function
void sendall(int sock, string &msg)
{
    // TODO: Convert to network order if necessary
    size_t numSent = 0;
    while (numSent < msg.length())
    {
        ssize_t res = send(sock, msg.data() + numSent, msg.length() - numSent, 0);
        if (res <= 0)
        {
            throw;
        }
        numSent += res;
    }
}

void *Talk(void *talkSocket)
{
    // look for a GET message, then reply with the
    // requested file. //! file from where??

    // Cast from void * to int * to recover the talk socket id
    // then delete the copy passed on the heap.

    // Read the request from the socket and parse it to extract
    // the action and the path, unencoding any %xx encodings.

    // Check to see if there's a plugin and, if there is,
    // whether this is a magic path intercepted by the plugin.

    // If it is intercepted, call the plugin's ProcessRequest( )
    // and send whatever's returned over the socket.

    // If it isn't intercepted, action must be "GET" and
    // the path must be safe.

    // If the path refers to a directory, access denied.
    // If the path refers to a file, write it to the socket.

    // Close the socket and return nullptr.

    //    YOUR CODE HERE
    int *temp_socket = reinterpret_cast<int *>(talkSocket);
    int talkSocketId = *temp_socket;
    delete temp_socket;

    std::string request_header;
    char buf;
    string bufStr;

    // TODO: Convert to host order if necessary
    while (!(request_header.size() >= 2 && (request_header[request_header.size() - 2] == '\r' && request_header[request_header.size() - 1] == '\n')))
    {

        recv(talkSocketId, &buf, 1, MSG_WAITALL);
        request_header.push_back(buf);
    }

    std::string action = request_header.substr(0, request_header.find(" "));
    std::string rest = request_header.substr(request_header.find(" ") + 1);

    std::string path = rest.substr(0, rest.find_first_of(" \r\n"));

    string unencodedStr = UnencodeUrlEncoding(path);

    if (Plugin && Plugin->MagicPath(path))
    { // if is a path plugin intercepts
        string result = Plugin->ProcessRequest(unencodedStr);
        sendall(talkSocketId, result);
        // send wtv's returned over socket
    }
    else
    {
        // GET
        // check that path is safe

        string fullpath = std::string(RootDirectory) + path;
        std::cerr << "Server received a request for " << fullpath << std::endl;
        if (action == "GET" && SafePath(path.c_str()))
        {
            // open file
            int fileDescriptor = open(fullpath.c_str(), O_RDONLY);
            if (fileDescriptor < 0)
            {
                std::cerr << "Server responded with HTTP/1.1 404 Not Found\n";
                FileNotFound(talkSocketId);
            }
            else
            {
                off_t size = FileSize(fileDescriptor);
                if (size == -1)
                { // file is directory
                    std::cerr << "Server responded with HTTP/1.1 403 Access Denied\n";
                    AccessDenied(talkSocketId);
                }
                else
                {
                    const char *mimeType = Mimetype(fullpath);
                  //   string fileBuf(size, '\0');

                    char *buf = new char[size + 1];
                    for(size_t i = 0; i < (size_t)size + 1; ++i) {
                        buf[i] = 0;
                    }

                    read(fileDescriptor, buf, size);

                    // make HTTP success and send header
                    std::string response;
                    response += "HTTP/1.1 200 OK\r\n";
                    response += "Content-Type: " + std::string(mimeType) + "\r\n";
                    response += "Content-Length: " + to_string(size) + "\r\n";
                    response += "Connection: close\r\n\r\n";
                    
                    response += buf;
                    
                    delete [] buf;
                    std::cerr << "Server responded with HTTP/1.1 200 OK\n";
                    sendall(talkSocketId, response);
                }
            }
            close(fileDescriptor);
            std::cerr << std::endl;
        }
    }

    close(talkSocketId);
    return nullptr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        cerr << "Usage:  " << argv[0] << " port rootdirectory" << endl;
        return 1;
    }

    int port = atoi(argv[1]);
    RootDirectory = argv[2];

    // Discard any trailing slash.  (Any path specified in
    // an HTTP header will have to start with /.)

    char *r = RootDirectory;
    if (*r)
    {
        do
            r++;
        while (*r);
        r--;
        if (*r == '/')
            *r = 0;
    }

    // We'll use two sockets, one for listening for new
    // connection requests, the other for talking to each
    // new client.

    int listenSocket, talkSocket;

    // Create socket address structures to go with each
    // socket.

    struct sockaddr_in listenAddress, talkAddress;
    // socklen_t talkAddressLength = sizeof(talkAddress);
    memset(&listenAddress, 0, sizeof(listenAddress));
    memset(&talkAddress, 0, sizeof(talkAddress));

    // Fill in details of where we'll listen.

    // We'll use the standard internet family of protocols.
    listenAddress.sin_family = AF_INET;

    // htons( ) transforms the port number from host (our)
    // byte-ordering into network byte-ordering (which could
    // be different).
    listenAddress.sin_port = htons(port);

    // INADDR_ANY means we'll accept connections to any IP
    // assigned to this machine.
    listenAddress.sin_addr.s_addr = htonl(INADDR_ANY);

    // Create the listenSocket, specifying that we'll r/w
    // it as a stream of bytes using TCP/IP.

    // Create TCP connection with IPv4
    listenSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocket < 0)
    {
        std::cerr << "Not able to allocate socket descriptor" << std::endl;
        return 1;
    }

    // Bind the listen socket to the IP address and protocol
    // where we'd like to listen for connections.
    bind(listenSocket, reinterpret_cast<sockaddr *>(&listenAddress), sizeof(listenAddress));

    // Begin listening for clients to connect to us.
    int result = listen(listenSocket, SOMAXCONN);
    if (result < 0)
    {
        std::cerr << "Listen call failed" << std::endl;
        return 1;
    }

    // The second argument to listen( ) specifies the maximum
    // number of connection requests that can be allowed to
    // stack up waiting for us to accept them before Linux
    // starts refusing or ignoring new ones.
    //
    // SOMAXCONN is a system-configured default maximum socket
    // queue length.  (Under WSL Ubuntu, it's defined as 128
    // in /usr/include/x86_64-linux-gnu/bits/socket.h.)

    // Accept each new connection and create a thread to talk with
    // the client over the new talk socket that's created by Linux
    // when we accept the connection.
    std::cerr << "Server has started\n";
    while (true)
    {

        talkSocket = accept(listenSocket, NULL, NULL);

        std::cerr << "Server has accepted connection\n";

        int *arg_socket = new int;
        *arg_socket = talkSocket;

        pthread_t worker_thread;
        pthread_create(&worker_thread, NULL, Talk, arg_socket);
        pthread_detach(worker_thread);
    }

    // When creating a child thread, you get to pass a void *,
    // usually used as a pointer to an object with whatever
    // information the child needs.

    // The talk socket is passed on the heap rather than with a
    // pointer to the local variable because we're going to quickly
    // overwrite that local variable with the next accept( ).  Since
    // this is multithreaded, we can't predict whether the child will
    // run before we do that.  The child will be responsible for
    // freeing the resource.  We do not wait for the child thread
    // to complete.
    //
    // (A simpler alternative in this particular case would be to
    // caste the int talksocket to a void *, knowing that a void *
    // must be at least as large as the int.  But that would not
    // demonstrate what to do in the general case.)

    close(listenSocket);
}

// bool PluginObject::MagicPath(const std::string path)
// {
// }

// std::string PluginObject::ProcessRequest(std::string request)
// {
// }

// PluginObject::~PluginObject()
// {
// }