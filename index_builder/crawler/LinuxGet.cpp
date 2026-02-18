#include "LinuxGet.h"
#include <cassert>
#include <iostream>
#include <netdb.h>
#include <openssl/ssl.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>
#include <zlib.h>

AddrInfoWrapper::AddrInfoWrapper(const char *host, const char *port) {
    memset(&hints, 0, sizeof(addrinfo));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    // after sucess address points to a linked list of addrinfo structures. each of which
    // specifies a socket address and information for use in creating a socket with which to use
    // that socket address.
    status = getaddrinfo(host, port, &hints, &head_addr);
}

AddrInfoWrapper::~AddrInfoWrapper() {
    if (status == 0) {
        freeaddrinfo(head_addr);
    }
}

std::string buildGetHTTPReq(const char *host, const char *path) {
    std::ostringstream oss;
    oss << "GET /" << path << " HTTP/1.1\r\n"
        << "Host: " << host << "\r\n"
        << "User-Agent: LinuxGetUrl/2.0 closedaiengine@umich.edu (Linux)\r\n"
        << "Accept: */*\r\n"
        << "Accept-Encoding: gzip\r\n"
        << "Connection: close\r\n\r\n";
    return oss.str(); // C++17 should do RVO
}

ParsedUrl::ParsedUrl(const char *url) {
    // Assumes url points to static text but
    // does not check.

    CompleteUrl = url;

    pathBuffer = new char[strlen(url) + 1];
    const char *f;
    char *t;
    for (t = pathBuffer, f = url; *t++ = *f++;)
        ;

    Service = pathBuffer;

    const char Colon = ':', Slash = '/';
    char *p;
    for (p = pathBuffer; *p && *p != Colon; p++)
        ;

    if (*p) {
        // Mark the end of the Service.
        *p++ = 0;

        if (*p == Slash)
            p++;
        if (*p == Slash)
            p++;

        Host = p;

        for (; *p && *p != Slash && *p != Colon; p++)
            ;

        if (*p == Colon) {
            // Port specified.  Skip over the colon and
            // the port number.
            *p++ = 0;
            Port = +p;
            for (; *p && *p != Slash; p++)
                ;
        } else {
            Port = url[4] == 's' ? "443" : "80"; // default to port 443 for HTTPS
        }

        if (*p)
            // Mark the end of the Host and Port.
            *p++ = 0;

        // Whatever remains is the Path.
        Path = p;
    } else
        Host = Path = p;
}

ParsedUrl::~ParsedUrl() { delete[] pathBuffer; }

void SocketWrapper::socket_init() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (is_ssl) {
        ssl_ctx = SSL_CTX_new(TLS_method());
        ssl = SSL_new(ssl_ctx);
        if (fd != -1) {
            SSL_set_fd(ssl, fd);
        }
    }
}

void SocketWrapper::socket_shutdown() {
    if (fd != -1) {
        if (is_ssl) {
            SSL_shutdown(ssl);
            SSL_free(ssl);
            SSL_CTX_free(ssl_ctx);
        }
        close(fd);
    }
}

int SocketWrapper::recv_wrapper(void *dest, size_t n) {
    if (is_ssl) {
        return SSL_read(ssl, dest, n);
    } else {
        return recv(fd, dest, n, 0);
    }
}

int SocketWrapper::send_wrapper(const void *dest, size_t n) {
    if (is_ssl) {
        return SSL_write(ssl, dest, n);
    } else {
        return send(fd, dest, n, 0);
    }
}

// FIXME: Got rid of initializer list, could this lead to performance overhead?
// This just looks way cleaner if we use the functions that we have already defined.
SocketWrapper::SocketWrapper(bool is_ssl_socket) : is_ssl(is_ssl_socket) { socket_init(); }

SocketWrapper::~SocketWrapper() { socket_shutdown(); }

bool SocketWrapper::connectToAddrInfo(addrinfo *address, const char *hostname) {
    if (is_ssl) {
        SSL_set_tlsext_host_name(ssl, hostname);
    }

    for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next) {
        if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0) {
            if (!is_ssl || SSL_connect(ssl) > 0) {
                return true;
            }
        }
    }

    return false;
}

bool SocketWrapper::sendData(const std::string &data) {
    size_t total = 0;
    const auto len = data.size();
    while (total < len) {
        auto sent = send_wrapper(data.data() + total, data.size() - total);
        if (sent == -1) {
            if (errno == EINTR)
                continue;

            return false;
        }
        total += sent;
    }
    return true;
}

void SocketWrapper::read_until_header_end(std::string &buffer) {
    char buf;
    while (!(buffer.size() >= 4 &&
             (buffer[buffer.size() - 1] == '\n' && buffer[buffer.size() - 2] == '\r' &&
              buffer[buffer.size() - 3] == '\n' && buffer[buffer.size() - 4] == '\r'))) {
        recv_wrapper(&buf, 1);
        buffer.push_back(buf);
    }
}

std::string gzip_decompress(std::string &buff) {
    
    gzFile *buffer = reinterpret_cast<gzFile*> (buff.data());

    std::string uncompressed_buffer;
    char temp_buf;

    while(gzread(*buffer, &temp_buf, 1) != 0) {
        uncompressed_buffer.push_back(temp_buf);
    }
    
    return uncompressed_buffer;
}

std::string SocketWrapper::recvData(std::string &redirect_link) {
    std::string response_header;
    std::string content_buffer;

    char buf;
    read_until_header_end(response_header);

    // If the response is not a 200 OK and not a redirect, then we cannot process

    // to_lower(response_header);

    if (response_header.find("200 OK") == std::string::npos &&
        response_header.find("301 Moved Permanently") == std::string::npos) {
        return content_buffer;
    }

    if (response_header.find("301 Moved Permanently") != std::string::npos) {

        // Account for case insensitivity?
        size_t redirect_link_index =
            std::min(response_header.find("Location: "), response_header.find("location: "));
        redirect_link_index += sizeof("location: ") - 1;
        size_t end_index = response_header.find_first_of(" \r\n", redirect_link_index);

        redirect_link =
            response_header.substr(redirect_link_index, end_index - redirect_link_index);

        return content_buffer;
    }

    // WE MUST HAVE A 200 OK RESPONSE SO WE RESET REDIRECT_LINK
    redirect_link = "";

    std::cerr << response_header << std::endl;

    // Find Content-Length: xxxxx part of header
    size_t content_length_index = std::min(response_header.find("Content-Length: "),
                                           response_header.find("content-length: "));
    size_t transfer_encoding_index = std::min(response_header.find("Transfer-Encoding: "),
                                              response_header.find("transfer-encoding: "));

    if (content_length_index != std::string::npos) {
        content_length_index += sizeof("Content-Length: ") - 1;

        size_t end_index = response_header.find_first_of(" \r\n", content_length_index);
        int content_length = std::stoi(std::string(response_header.begin() + content_length_index,
                                                   response_header.begin() + end_index));

        content_buffer.resize(content_length);

        int bytes_recv = 0;

        do {
            bytes_recv += recv_wrapper(content_buffer.data() + bytes_recv, content_length);
        } while (bytes_recv < content_length);

        size_t content_encoding_index = std::min(response_header.find("Content-Encoding: "), response_header.find("content-encoding: "));
        if(content_encoding_index != std::string::npos) {
            
            content_encoding_index += sizeof("Content-Encoding: ") - 1;
            end_index = response_header.find_first_of(" \r\n", content_encoding_index);
            std::string encoding = response_header.substr(content_encoding_index, end_index - content_encoding_index);

            if(encoding == "gzip") {
                return gzip_decompress(content_buffer);
            }

        }

    } else if (transfer_encoding_index != std::string::npos) {
        transfer_encoding_index += sizeof("Transfer-Encoding: ") - 1;

        size_t end_index = response_header.find_first_of(" \r\n", transfer_encoding_index);

        std::string encoding_type =
            response_header.substr(transfer_encoding_index, end_index - transfer_encoding_index);

        /*
        Each chunk is some data followed by \r\n
        The last chunk is just an empty chunk, which means, that when we encounter /r/n/r/n we know
        to stop reading Do we even need to strip \r\n ???
        */
        if (encoding_type == "chunked") {
            read_until_header_end(content_buffer);
        } else if (encoding_type == "gzip") {
            // TODO: Handle gzip'd content using zlib stuff
            return gzip_decompress(content_buffer);
        }
    }
    return content_buffer;
}
