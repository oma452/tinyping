#ifndef TINYPING_NET_H
#define TINYPING_NET_H

#include <stddef.h>
#include <stdint.h>

#define TINYPING_MAX_MESSAGE_SIZE (16U * 1024U * 1024U)

/* connect_to_host() returns this after printing the resolver error itself;
 * any other negative value means errno describes the failure. */
#define TINYPING_RESOLVE_FAILED (-2)

int send_all(int fd, const void *buffer, size_t length);
int recv_all(int fd, void *buffer, size_t length);
int connect_to_host(const char *host, const char *port);
int set_tcp_nodelay(int fd, int enabled);
int send_server_configuration(int fd, int tcp_nodelay);
int receive_server_configuration(int fd, int *tcp_nodelay);
uint32_t encode_message_length(size_t length);
size_t decode_message_length(uint32_t encoded_length);

#endif
