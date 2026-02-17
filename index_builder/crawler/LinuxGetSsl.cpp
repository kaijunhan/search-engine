#include "LinuxGetSsl.h"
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

ParsedUrlSSL::ParsedUrlSSL(const char *url) {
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
            Port = "443"; // default to port 443 for HTTPS
        }

        if (*p)
            // Mark the end of the Host and Port.
            *p++ = 0;

        // Whatever remains is the Path.
        Path = p;
    } else
        Host = Path = p;
}

ParsedUrlSSL::~ParsedUrlSSL() { delete[] pathBuffer; }

SSLTCPv4Socket::SSLTCPv4Socket()
    : fd(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)), ssl_ctx(SSL_CTX_new(TLS_method())),
      ssl(SSL_new(ssl_ctx)) {
    if (fd != -1) {
        SSL_set_fd(ssl, fd);
    }
}

SSLTCPv4Socket::~SSLTCPv4Socket() {
    if (fd != -1) {
        SSL_shutdown(ssl);
        SSL_free(ssl);
        close(fd);
        SSL_CTX_free(ssl_ctx);
    }
}

bool SSLTCPv4Socket::connectToAddrInfo(addrinfo *address, const char *hostname) {
    SSL_set_tlsext_host_name(ssl, hostname);
    for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next) {
        if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0 && SSL_connect(ssl) > 0) {

            return true;
        }
    }

    std::cerr << SSL_get_error(ssl, SSL_connect(ssl)) << std::endl;

    return false;
}

bool SSLTCPv4Socket::sendData(const std::string &data) const {
    size_t total = 0;
    const auto len = data.size();
    while (total < len) {
        auto sent = SSL_write(ssl, data.data() + total, data.size() - total);
        if (sent == -1) {
            if (errno == EINTR)
                continue;

            std::cerr << SSL_get_error(ssl, sent) << std::endl;
            return false;
        }
        total += sent;
    }
    return true;
}

std::vector<char> SSLTCPv4Socket::recvData() const {

    /*
    static char buffer[512];
    int bytes;
    while ((bytes = SSL_read(ssl, buffer, sizeof(buffer))) > 0)
    {
        data.append(buffer, buffer + bytes);
    }
    return true;
    */

    std::string response_header;

    std::vector<char> content_buffer;

    char buf;

    while (
        !(response_header.size() >= 4 && (response_header[response_header.size() - 1] == '\n' &&
                                          response_header[response_header.size() - 2] == '\r' &&
                                          response_header[response_header.size() - 3] == '\n' &&
                                          response_header[response_header.size() - 4] == '\r'))) {
        SSL_read(ssl, &buf, 1);
        response_header.push_back(buf);
    }

    /*
    TODO:

    1.) Handle redirects of the form:
    HTTP/1.1 301 Moved Permanently
    Content-Length: 0
    Location: https://github.com/

    2.) Handle chunked responses - DONE
    3.) Handle gzip'd content
    */

    // If the response is not a 200 OK, then we cannot process
    if (response_header.find("200 OK") == std::string::npos) {
        return content_buffer;
    }

    // Find Content-Length: xxxxx part of header
    size_t content_length_index = response_header.find("Content-Length: ");
    size_t transfer_encoding_index = response_header.find("Transfer-Encoding: ");

    if (content_length_index != std::string::npos) {
        content_length_index += sizeof("Content-Length: ") - 1;

        size_t end_index = response_header.find_first_of(" \r\n", content_length_index);
        int content_length = std::stoi(std::string(response_header.begin() + content_length_index,
                                                   response_header.begin() + end_index));

        content_buffer.resize(content_length);

        int bytes_recv = 0;

        do {
            bytes_recv += SSL_read(ssl, content_buffer.data() + bytes_recv, content_length);
        } while (bytes_recv <= content_length);

    } else if (transfer_encoding_index != std::string::npos) {
        transfer_encoding_index += sizeof("Transfer-Encoding: ") - 1;

        size_t end_index = response_header.find_first_of(" \r\n", transfer_encoding_index);
        
        std::string encoding_type =
            response_header.substr(transfer_encoding_index, end_index - transfer_encoding_index);

        /*
        Each chunk is some data followed by \r\n
        The last chunk is just an empty chunk, which means, that when we encounter /r/n/r/n we know to stop reading
        Do we even need to strip \r\n ???
        */
        if (encoding_type == "chunked") {
            while (!(content_buffer.size() >= 4 &&
                     (content_buffer[content_buffer.size() - 1] == '\n' &&
                      content_buffer[content_buffer.size() - 2] == '\r' &&
                      content_buffer[content_buffer.size() - 3] == '\n' &&
                      content_buffer[content_buffer.size() - 4] == '\r'))) {
            
                SSL_read(ssl, &buf, 1);
                content_buffer.push_back(buf);
                
            }
        }
    }
    return content_buffer;
}
