#include "server.h"

#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* Drop a client that sends or reads nothing for this long, so an idle or
 * stuck connection cannot hold server resources forever. */
#define CLIENT_IDLE_TIMEOUT_SECONDS 60

static int
accept_error_is_transient(int error)
{
    /* A client can abort between the handshake and accept(); Linux also
     * reports some pending network errors through accept(). None of these
     * mean the listening socket is broken. */
    switch (error) {
    case EINTR:
    case ECONNABORTED:
    case EPROTO:
    case ENETDOWN:
    case ENETUNREACH:
    case EHOSTUNREACH:
    case ENOPROTOOPT:
    case EOPNOTSUPP:
        return 1;
    default:
        return 0;
    }
}

static int
serve_client(int client_fd, int tcp_nodelay)
{
    unsigned char *frame = NULL;
    size_t frame_capacity = 0;
    int status = -1;

    struct timeval idle_timeout = {CLIENT_IDLE_TIMEOUT_SECONDS, 0};

    if (setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &idle_timeout,
                   sizeof(idle_timeout)) != 0 ||
        setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &idle_timeout,
                   sizeof(idle_timeout)) != 0 ||
        set_tcp_nodelay(client_fd, tcp_nodelay) != 0 ||
        send_server_configuration(client_fd, tcp_nodelay) != 0) {
        goto cleanup;
    }

    for (;;) {
        uint32_t header;
        size_t message_size;
        size_t frame_size;
        unsigned char *new_frame;
        int receive_result = recv_all(client_fd, &header, sizeof(header));

        if (receive_result == 1) {
            status = 0;
            goto cleanup;
        }
        if (receive_result == -1) {
            goto cleanup;
        }

        message_size = decode_message_length(header);
        if (message_size == 0 || message_size > TINYPING_MAX_MESSAGE_SIZE) {
            errno = EMSGSIZE;
            goto cleanup;
        }
        frame_size = sizeof(header) + message_size;
        if (frame_size > frame_capacity) {
            new_frame = realloc(frame, frame_size);
            if (new_frame == NULL) {
                goto cleanup;
            }
            frame = new_frame;
            frame_capacity = frame_size;
        }
        memcpy(frame, &header, sizeof(header));
        if (recv_all(client_fd, frame + sizeof(header), message_size) != 0 ||
            send_all(client_fd, frame, frame_size) != 0) {
            goto cleanup;
        }
    }

cleanup:
    if (status != 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        fprintf(stderr, "server: client idle for %d s, closing connection\n",
                CLIENT_IDLE_TIMEOUT_SECONDS);
        errno = ETIMEDOUT;
    }
    free(frame);
    return status;
}

int
server_run(const char *port, int tcp_nodelay)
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

    {
        /* Each client is served by its own child process. SA_NOCLDWAIT lets
         * the kernel reap finished children so no zombies accumulate. */
        struct sigaction reap_children = {0};

        reap_children.sa_handler = SIG_DFL;
        reap_children.sa_flags = SA_NOCLDWAIT;
        if (sigemptyset(&reap_children.sa_mask) != 0 ||
            sigaction(SIGCHLD, &reap_children, NULL) != 0) {
            perror("server: sigaction");
            (void)close(listen_fd);
            return -1;
        }
    }

    printf("tinyping server listening on port %s (TCP_NODELAY %s)\n", port,
           tcp_nodelay ? "enabled" : "disabled");
    fflush(stdout);
    for (;;) {
        pid_t child;
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            if (accept_error_is_transient(errno)) {
                continue;
            }
            perror("server: accept");
            (void)close(listen_fd);
            return -1;
        }

        printf("client connected\n");
        fflush(stdout);
        child = fork();
        if (child < 0) {
            perror("server: fork");
            (void)close(client_fd);
            continue;
        }
        if (child == 0) {
            int child_status = EXIT_SUCCESS;

            (void)close(listen_fd);
            if (serve_client(client_fd, tcp_nodelay) != 0) {
                perror("server: client connection");
                child_status = EXIT_FAILURE;
            } else {
                printf("client disconnected\n");
                fflush(stdout);
            }
            (void)close(client_fd);
            _exit(child_status);
        }
        (void)close(client_fd);
    }
}
