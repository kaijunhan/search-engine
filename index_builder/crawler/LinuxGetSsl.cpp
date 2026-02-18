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

void SSLTCPv4Socket::socket_init() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ssl_ctx = SSL_CTX_new(TLS_method());
    ssl = SSL_new(ssl_ctx);
    if (fd != -1) {
        SSL_set_fd(ssl, fd);
    }
}

void SSLTCPv4Socket::socket_shutdown() {
    if (fd != -1) {
        SSL_shutdown(ssl);
        SSL_free(ssl);
        close(fd);
        SSL_CTX_free(ssl_ctx);
    }
}

// FIXME: Got rid of initializer list, could this lead to performance overhead?
// This just looks way cleaner if we use the functions that we have already defined.
SSLTCPv4Socket::SSLTCPv4Socket() { socket_init(); }

SSLTCPv4Socket::~SSLTCPv4Socket() { socket_shutdown(); }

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

void SSLTCPv4Socket::read_until_header_end(std::string &buffer) {
    char buf;
    while (!(buffer.size() >= 4 &&
             (buffer[buffer.size() - 1] == '\n' && buffer[buffer.size() - 2] == '\r' &&
              buffer[buffer.size() - 3] == '\n' && buffer[buffer.size() - 4] == '\r'))) {
        SSL_read(ssl, &buf, 1);
        buffer.push_back(buf);
    }
}

std::string SSLTCPv4Socket::recvData(std::string &redirect_link) {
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

    if(response_header.find("301 Moved Permanently") != std::string::npos) {

        //Account for case insensitivity?
        size_t redirect_link_index = std::min(response_header.find("Location: "), response_header.find("location: "));
        redirect_link_index += sizeof("location: ") - 1;
        size_t end_index = response_header.find_first_of(" \r\n", redirect_link_index);
        
        redirect_link =  response_header.substr(redirect_link_index, end_index - redirect_link_index);
        
        return content_buffer;
    }

    //WE MUST HAVE A 200 OK RESPONSE SO WE RESET REDIRECT_LINK
    redirect_link = "";

    
    std::cerr << response_header << std::endl;

    // Find Content-Length: xxxxx part of header
    size_t content_length_index = std::min(response_header.find("Content-Length: "), response_header.find("content-length: "));
    size_t transfer_encoding_index = std::min(response_header.find("Transfer-Encoding: "), response_header.find("transfer-encoding: "));

    if (content_length_index != std::string::npos) {
        content_length_index += sizeof("Content-Length: ") - 1;

        size_t end_index = response_header.find_first_of(" \r\n", content_length_index);
        int content_length = std::stoi(std::string(response_header.begin() + content_length_index,
                                                   response_header.begin() + end_index));

        content_buffer.resize(content_length);

        int bytes_recv = 0;

        do {
            bytes_recv += SSL_read(ssl, content_buffer.data() + bytes_recv, content_length);
        } while (bytes_recv < content_length);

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
        }
    }
    return content_buffer;
}
