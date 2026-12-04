#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

int
send_all(int fd, const void *buffer, size_t length)
{
    const unsigned char *cursor = buffer;
    size_t sent = 0;

    while (sent < length) {
        ssize_t result = send(fd, cursor + sent, length - sent, 0);
        if (result > 0) {
            sent += (size_t)result;
        } else if (result < 0 && errno == EINTR) {
            continue;
        } else {
            if (result == 0) {
                errno = EPIPE;
            }
            return -1;
        }
    }

    return 0;
}

int
recv_all(int fd, void *buffer, size_t length)
{
    unsigned char *cursor = buffer;
    size_t received = 0;

    while (received < length) {
        ssize_t result = recv(fd, cursor + received, length - received, 0);
        if (result > 0) {
            received += (size_t)result;
        } else if (result == 0) {
            if (received == 0) {
                return 1;
            }
            errno = ECONNRESET;
            return -1;
        } else if (errno != EINTR) {
            return -1;
        }
    }

    return 0;
}

int
connect_to_host(const char *host, const char *port)
{
    struct addrinfo hints = {0};
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
    int fd = -1;
    int saved_error = 0;
    int lookup_result;

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    lookup_result = getaddrinfo(host, port, &hints, &addresses);
    if (lookup_result != 0) {
        fprintf(stderr, "cannot resolve %s:%s: %s\n", host, port,
                gai_strerror(lookup_result));
        return TINYPING_RESOLVE_FAILED;
    }

    for (address = addresses; address != NULL; address = address->ai_next) {
        fd = socket(address->ai_family, address->ai_socktype,
                    address->ai_protocol);
        if (fd < 0) {
            saved_error = errno;
            continue;
        }
        if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) {
            break;
        }
        saved_error = errno;
        (void)close(fd);
        fd = -1;
    }

    freeaddrinfo(addresses);
    if (fd < 0) {
        errno = saved_error != 0 ? saved_error : ECONNREFUSED;
    }
    return fd;
}

int
set_tcp_nodelay(int fd, int enabled)
{
    int value = enabled != 0;

    return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &value, sizeof(value));
}

int
send_server_configuration(int fd, int tcp_nodelay)
{
    const unsigned char greeting[] = {
        'T', 'P', 'N', 'G', (unsigned char)(tcp_nodelay != 0)
    };

    return send_all(fd, greeting, sizeof(greeting));
}

int
receive_server_configuration(int fd, int *tcp_nodelay)
{
    unsigned char greeting[5];
    int result;

    result = recv_all(fd, greeting, sizeof(greeting));
    if (result != 0) {
        if (result == 1) {
            errno = ECONNRESET;
        }
        return -1;
    }
    if (greeting[0] != 'T' || greeting[1] != 'P' || greeting[2] != 'N' ||
        greeting[3] != 'G' || greeting[4] > 1) {
        errno = EPROTO;
        return -1;
    }

    *tcp_nodelay = greeting[4];
    return 0;
}

uint32_t
encode_message_length(size_t length)
{
    return htonl((uint32_t)length);
}

size_t
decode_message_length(uint32_t encoded_length)
{
    return (size_t)ntohl(encoded_length);
}
