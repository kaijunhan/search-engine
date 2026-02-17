// #include <string.h>
// #include <unistd.h>
// #include <sys/types.h>
// #include <sys/socket.h>
// #include <netdb.h>
// #include <openssl/ssl.h>
// #include <sstream>
// #include <vector>
// #include <cassert>
// #include "LinuxGetSsl.h"
// #include <iostream>

// ParsedUrl::ParsedUrl(const char *url)
// {
//     // Assumes url points to static text but
//     // does not check.

//     CompleteUrl = url;

//     pathBuffer = new char[strlen(url) + 1];
//     const char *f;
//     char *t;
//     for (t = pathBuffer, f = url; *t++ = *f++;)
//         ;

//     Service = pathBuffer;

//     const char Colon = ':', Slash = '/';
//     char *p;
//     for (p = pathBuffer; *p && *p != Colon; p++)
//         ;

//     if (*p)
//     {
//         // Mark the end of the Service.
//         *p++ = 0;

//         if (*p == Slash)
//             p++;
//         if (*p == Slash)
//             p++;

//         Host = p;

//         for (; *p && *p != Slash && *p != Colon; p++)
//             ;

//         if (*p == Colon)
//         {
//             // Port specified.  Skip over the colon and
//             // the port number.
//             *p++ = 0;
//             Port = +p;
//             for (; *p && *p != Slash; p++)
//                 ;
//         }
//         else
//         {
//             Port = "443"; // default to port 443 for HTTPS
//         }

//         if (*p)
//             // Mark the end of the Host and Port.
//             *p++ = 0;

//         // Whatever remains is the Path.
//         Path = p;
//     }
//     else
//         Host = Path = p;
// }

// ParsedUrl::~ParsedUrl()
// {
//     delete[] pathBuffer;
// }



// SSLTCPv4Socket::SSLTCPv4Socket() : fd(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)),
//                        ssl_ctx(SSL_CTX_new(SSLv23_method())),
//                        ssl(SSL_new(ssl_ctx))
// {
//     if (fd != -1)
//     {
//         SSL_set_fd(ssl, fd);
//     }
// }


// SSLTCPv4Socket::~SSLTCPv4Socket()
// {
//     if (fd != -1)
//     {
//         SSL_shutdown(ssl);
//         SSL_free(ssl);
//         close(fd);
//         SSL_CTX_free(ssl_ctx);
//     }
// }

// bool SSLTCPv4Socket::connectToAddrInfo(addrinfo *address, const char* hostname)
// {
//     SSL_set_tlsext_host_name(ssl, hostname);
//     for (addrinfo *curr_addr = address; curr_addr != nullptr; curr_addr = curr_addr->ai_next)
//     {
//         if (connect(fd, curr_addr->ai_addr, curr_addr->ai_addrlen) == 0)
//         {
//             SSL_connect(ssl);
//             return true;
//         }
//     }
//     return false;
// }

// bool SSLTCPv4Socket::sendData(const std::string &data) const
// {
//     size_t total = 0;
//     const auto len = data.size();
//     while (total < len)
//     {
//         auto sent = SSL_write(ssl, data.data() + total, data.size() - total);
//         if (sent == -1)
//         {
//             if (errno == EINTR)
//                 continue;
//             return false;
//         }
//         total += sent;
//     }
//     return true;
// }

// std::vector<char> SSLTCPv4Socket::recvData() const
// {

//     /*
//     static char buffer[512];
//     int bytes;
//     while ((bytes = SSL_read(ssl, buffer, sizeof(buffer))) > 0)
//     {
//         data.append(buffer, buffer + bytes);
//     }
//     return true;
//     */


//     std::string response_header;
    
//     std::vector<char> content_buffer;

//     char buf;


//     while(!(response_header.size() >= 4 && (
//     response_header[response_header.size()-1] == '\n' && 
//     response_header[response_header.size()-2] == '\r' && 
//     response_header[response_header.size()-3] == '\n' && 
//     response_header[response_header.size()-4] == '\r'))) {
//         SSL_read(ssl, &buf, 1);
//         response_header.push_back(buf);
//     }

//     //If the response is not a 200 OK, then we cannot process
//     if(response_header.find("200 OK") == std::string::npos) {
//         return content_buffer;
//     }


    
//     //Find Content-Length: xxxxx part of header
//     size_t length_index = response_header.find("Content-Length: ");
//     assert(length_index != std::string::npos);
//     length_index += sizeof("Content-Length: ");

//     size_t space_index = response_header.find_first_of(" \r\n", length_index);
//     int content_length = std::stoi(std::string(response_header.begin() + length_index, response_header.begin() + space_index));

    
//     content_buffer.resize(content_length);

//     int bytes_recv = 0;

//     do {
//         bytes_recv += SSL_read(ssl, content_buffer.data() + bytes_recv, content_length);
//     } while(bytes_recv <= content_length);

//     return content_buffer;
// }


// AddrInfoWrapper::AddrInfoWrapper(const char *host, const char *port)
// {
//     memset(&hints, 0, sizeof(addrinfo));
//     hints.ai_family = AF_INET;
//     hints.ai_socktype = SOCK_STREAM;
//     hints.ai_protocol = IPPROTO_TCP;
//     // after sucess address points to a linked list of addrinfo structures. each of which specifies a socket address and information for use in creating a socket with which to use that socket address.
//     status = getaddrinfo(host, port, &hints, &head_addr);
// }

// AddrInfoWrapper::~AddrInfoWrapper()
// {
//     if (status == 0)
//     {
//         freeaddrinfo(head_addr);
//     }
// }


// std::string buildGetHTTPReq(const char *host, const char *path)
//     {
//     std::ostringstream oss;
//     oss << "GET /" << path << " HTTP/1.1\r\n"
//         << "Host: " << host << "\r\n"
//         << "User-Agent: LinuxGetUrl/2.0 adahad@umich.edu (Linux)\r\n"
//         << "Accept: */*\r\n"
//         << "Accept-Encoding: identity\r\n"
//         << "Connection: close\r\n\r\n";
//     return oss.str(); // C++17 should do RVO
//     }
