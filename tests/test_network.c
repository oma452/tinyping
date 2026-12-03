#include "net.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define TEST_PAYLOAD_SIZE (2U * 1024U * 1024U)

int
main(void)
{
    int sockets[2];
    pid_t child;
    unsigned char *payload;
    unsigned char *received;
    size_t index;
    int child_status;
    int send_buffer_size = 4096;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0) {
        perror("socketpair");
        return EXIT_FAILURE;
    }
    if (setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &send_buffer_size,
                   sizeof(send_buffer_size)) != 0) {
        perror("setsockopt");
        close(sockets[0]);
        close(sockets[1]);
        return EXIT_FAILURE;
    }
    payload = malloc(TEST_PAYLOAD_SIZE);
    received = malloc(TEST_PAYLOAD_SIZE);
    if (payload == NULL || received == NULL) {
        perror("malloc");
        free(payload);
        free(received);
        close(sockets[0]);
        close(sockets[1]);
        return EXIT_FAILURE;
    }
    for (index = 0; index < TEST_PAYLOAD_SIZE; index++) {
        payload[index] = (unsigned char)(index % 251U);
    }

    child = fork();
    if (child < 0) {
        perror("fork");
        free(payload);
        free(received);
        close(sockets[0]);
        close(sockets[1]);
        return EXIT_FAILURE;
    }
    if (child == 0) {
        close(sockets[0]);
        if (recv_all(sockets[1], received, TEST_PAYLOAD_SIZE) != 0) {
            _exit(EXIT_FAILURE);
        }
        for (index = 0; index < TEST_PAYLOAD_SIZE; index++) {
            if (received[index] != (unsigned char)(index % 251U)) {
                _exit(EXIT_FAILURE);
            }
        }
        close(sockets[1]);
        _exit(EXIT_SUCCESS);
    }

    close(sockets[1]);
    if (send_all(sockets[0], payload, TEST_PAYLOAD_SIZE) != 0) {
        perror("send_all");
        close(sockets[0]);
        waitpid(child, &child_status, 0);
        free(payload);
        free(received);
        return EXIT_FAILURE;
    }
    close(sockets[0]);
    free(payload);
    if (waitpid(child, &child_status, 0) != child ||
        !WIFEXITED(child_status) || WEXITSTATUS(child_status) != EXIT_SUCCESS) {
        fprintf(stderr, "partial-transfer test failed\n");
        return EXIT_FAILURE;
    }
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0) {
        perror("socketpair for disconnect test");
        return EXIT_FAILURE;
    }
    close(sockets[1]);
    if (recv_all(sockets[0], received, 1) != 1) {
        fprintf(stderr, "clean disconnect was not detected\n");
        close(sockets[0]);
        return EXIT_FAILURE;
    }
    close(sockets[0]);

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0) {
        perror("socketpair for truncated transfer test");
        return EXIT_FAILURE;
    }
    if (write(sockets[0], "x", 1) != 1) {
        perror("write for truncated transfer test");
        close(sockets[0]);
        close(sockets[1]);
        return EXIT_FAILURE;
    }
    close(sockets[0]);
    errno = 0;
    if (recv_all(sockets[1], received, 2) != -1 || errno != ECONNRESET) {
        fprintf(stderr, "truncated transfer was not detected\n");
        close(sockets[1]);
        return EXIT_FAILURE;
    }
    close(sockets[1]);
    free(received);
    puts("partial send/receive test passed");
    return EXIT_SUCCESS;
}
