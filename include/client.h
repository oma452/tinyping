#ifndef TINYPING_CLIENT_H
#define TINYPING_CLIENT_H

#include <stddef.h>

int client_run(const char *host, const char *port, size_t message_size,
               size_t iterations, int tcp_nodelay);
int client_sweep(const char *host, const char *port, size_t iterations,
                 int tcp_nodelay, const char *csv_path);

#endif
