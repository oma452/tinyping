#include "server.h"

#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int
serve_client(int client_fd)
{
    for (;;) {
        uint32_t header;
        size_t message_size;
        unsigned char *message;
        int receive_result = recv_all(client_fd, &header, sizeof(header));

        if (receive_result == 1) {
            return 0;
        }
        if (receive_result == -1) {
            return -1;
        }

        message_size = decode_message_length(header);
        if (message_size > SIZE_MAX - sizeof(header)) {
            errno = EMSGSIZE;
            return -1;
        }
        message = malloc(sizeof(header) + message_size);
        if (message == NULL) {
            return -1;
        }
        memcpy(message, &header, sizeof(header));
        if (recv_all(client_fd, message + sizeof(header), message_size) != 0 ||
            send_all(client_fd, message, sizeof(header) + message_size) != 0) {
            free(message);
            return -1;
        }
        free(message);
    }
}

int
server_run(const char *port)
{
    struct addrinfo hints = {0};
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
    int listen_fd = -1;
    int saved_error = 0;
    int lookup_result;

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    lookup_result = getaddrinfo(NULL, port, &hints, &addresses);
    if (lookup_result != 0) {
        fprintf(stderr, "server: cannot resolve bind address: %s\n",
                gai_strerror(lookup_result));
        return -1;
    }

    for (address = addresses; address != NULL; address = address->ai_next) {
        int reuse_address = 1;

        listen_fd = socket(address->ai_family, address->ai_socktype,
                           address->ai_protocol);
        if (listen_fd < 0) {
            saved_error = errno;
            continue;
        }
        if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address,
                       sizeof(reuse_address)) != 0 ||
            bind(listen_fd, address->ai_addr, address->ai_addrlen) != 0 ||
            listen(listen_fd, SOMAXCONN) != 0) {
            saved_error = errno;
            (void)close(listen_fd);
            listen_fd = -1;
            continue;
        }
        break;
    }
    freeaddrinfo(addresses);

    if (listen_fd < 0) {
        errno = saved_error != 0 ? saved_error : EADDRNOTAVAIL;
        perror("server: socket/bind/listen");
        return -1;
    }

    printf("tinyping server listening on port %s\n", port);
    fflush(stdout);
    for (;;) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("server: accept");
            (void)close(listen_fd);
            return -1;
        }

        printf("client connected\n");
        fflush(stdout);
        if (serve_client(client_fd) != 0) {
            perror("server: client connection");
        } else {
            printf("client disconnected\n");
            fflush(stdout);
        }
        (void)close(client_fd);
    }
}
