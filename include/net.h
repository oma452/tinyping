#ifndef TINYPING_NET_H
#define TINYPING_NET_H

#include <stddef.h>
#include <stdint.h>

int send_all(int fd, const void *buffer, size_t length);
int recv_all(int fd, void *buffer, size_t length);
int connect_to_host(const char *host, const char *port);
int set_tcp_nodelay(int fd, int enabled);
uint32_t encode_message_length(size_t length);
size_t decode_message_length(uint32_t encoded_length);

#endif
