#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <sstream>

#include <iostream>

class ParsedUrl
{
public:
    const char *CompleteUrl;
    const char *Service, *Host, *Port, *Path;

    ParsedUrl(const char *url)
    {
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

        if (*p)
        {
            // Mark the end of the Service.
            *p++ = 0;

            if (*p == Slash)
                p++;
            if (*p == Slash)
                p++;

            Host = p;

            for (; *p && *p != Slash && *p != Colon; p++)
                ;

            if (*p == Colon)
            {
                // Port specified.  Skip over the colon and
                // the port number.
                *p++ = 0;
                Port = +p;
                for (; *p && *p != Slash; p++)
                    ;
            }
            else
            {
                Port = "443"; // default to port 443 for HTTPS
            }

            if (*p)
                // Mark the end of the Host and Port.
                *p++ = 0;

            // Whatever remains is the Path.
            Path = p;
        }
        else
            Host = Path = p;
    }

    ~ParsedUrl()
    {
        delete[] pathBuffer;
    }

private:
    char *pathBuffer;
};

class SSLTCPv4Socket
{
public:
    const int fd;
    SSL_CTX *ssl_ctx;
    SSL *ssl;
    SSLTCPv4Socket() : fd(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)),
                       ssl_ctx(SSL_CTX_new(SSLv23_method())),
                       ssl(SSL_new(ssl_ctx))
    {
        if (fd != -1)
        {
            SSL_set_fd(ssl, fd);
        }
    };
    ~SSLTCPv4Socket()
    {
        if (fd != -1)
        {
            SSL_shutdown(ssl);
            SSL_free(ssl);
            close(fd);
            SSL_CTX_free(ssl_ctx);
        }
    }

    bool connectToAddrInfo(addrinfo *address, const char* hostname)
    {
        SSL_set_tlsext_host_name(ssl, hostname);
        for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next)
        {
            if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0)
            {
                SSL_connect(ssl);
                return true;
            }
        }
        return false;
    }

    bool sendData(const std::string &data) const
    {
        size_t total = 0;
        const auto len = data.size();
        while (total < len)
        {
            auto sent = SSL_write(ssl, data.data() + total, data.size() - total);
            if (sent == -1)
            {
                if (errno == EINTR)
                    continue;
                return false;
            }
            total += sent;
        }
        return true;
    }

    bool recvData(std::string &data) const
    {
        static char buffer[512];
        int bytes;
        while ((bytes = SSL_read(ssl, buffer, sizeof(buffer))) > 0)
        {
            data.append(buffer, buffer + bytes);
        }
        return true;
    }

    void receiveAndWrite()
    {
        static constexpr auto stdout_fd = 1;
        std::string response;
        response.reserve(8192);
        recvData(response);
        const auto *curr =
            response.data() +
            4; // start 4 away since \r\n\r\n can only appear on 4th char onwards
        const auto *end = response.data() + response.size();
        while (curr < end)
        {
            if (*curr == '\n' && *(curr - 1) == '\r' && *(curr - 2) == '\n' &&
                *(curr - 3) == '\r')
            {
                ++curr; // go 1 past \n
                break;
            }
            ++curr;
        }
        write(stdout_fd, curr, end - curr);
    }
};

class AddrInfoWrapper
{
public:
    int status;
    addrinfo *head_addr;

    AddrInfoWrapper(const char *host, const char *port)
    {
        memset(&hints, 0, sizeof(addrinfo));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        // after sucess address points to a linked list of addrinfo structures. each of which specifies a socket address and information for use in creating a socket with which to use that socket address.
        status = getaddrinfo(host, port, &hints, &head_addr);
    }

    ~AddrInfoWrapper()
    {
        if (status == 0)
        {
            freeaddrinfo(head_addr);
        }
    }

private:
    addrinfo hints;
};

std::string buildGetHTTPReq(const char *host, const char *path)
{
    std::ostringstream oss;
    oss << "GET /" << path << " HTTP/1.1\r\n"
        << "Host: " << host << "\r\n"
        << "User-Agent: LinuxGetUrl/2.0 adahad@umich.edu (Linux)\r\n"
        << "Accept: */*\r\n"
        << "Accept-Encoding: identity\r\n"
        << "Connection: close\r\n\r\n";
    return oss.str(); // C++17 should do RVO
}

int main(int argc, char **argv)
{

    if (argc != 2)
    {
        std::cerr << "Usage: " << argv[0] << " url" << std::endl;
        return 1;
    }

    // Parse the URL
    ParsedUrl url(argv[1]);

    // Get the host address.
    auto addr_info = AddrInfoWrapper(url.Host, url.Port);
    if (addr_info.status != 0)
    {
        fprintf(stderr, "getaddrinfo error: %s\n", gai_strerror(addr_info.status));
        return 0;
    }

    SSL_library_init(); // SSLTCPv4Socket uses SSL

    // Create a TCP/IP socket.
    auto ssl_socket = SSLTCPv4Socket();
    if (ssl_socket.fd == -1)
    {
        return -1;
    }

    
    // Connect the socket to the host address, and connect it to SSL
    if (!ssl_socket.connectToAddrInfo(addr_info.head_addr, url.Host))
    {
        return -1;
    }

    // Send a GET message.
    auto response = buildGetHTTPReq(url.Host, url.Path);
    if (!ssl_socket.sendData(response))
    {
        return -1;
    }

    // Read from the socket until there's no more data, copying it to
    // stdout.
    ssl_socket.receiveAndWrite();
}