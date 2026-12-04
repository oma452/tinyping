#ifndef TINYPING_CLIENT_H
#define TINYPING_CLIENT_H

#include <stddef.h>

typedef struct {
    size_t message_size;  /* ignored by client_sweep */
    size_t iterations;
    int tcp_nodelay;
    int split_writes;     /* send header and payload in separate writes */
    const char *csv_path; /* NULL: no CSV for a single run */
} client_options_t;

int client_run(const char *host, const char *port,
               const client_options_t *options);
int client_sweep(const char *host, const char *port,
                 const client_options_t *options);

#endif
