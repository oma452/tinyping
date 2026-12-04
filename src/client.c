#include "client.h"

#include "benchmark.h"
#include "net.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define SWEEP_MAX_MESSAGE_SIZE (1024U * 1024U)

typedef struct {
    int fd;
    int server_tcp_nodelay;
    FILE *csv;
} client_session_t;

static int
write_csv_header(FILE *csv)
{
    return fprintf(csv,
                   "message_size_bytes,iterations,average_rtt_ms,"
                   "median_rtt_ms,p95_rtt_ms,min_rtt_ms,max_rtt_ms,"
                   "throughput_mb_s,client_tcp_nodelay,"
                   "server_tcp_nodelay,split_writes\n") < 0
               ? -1
               : 0;
}

static int
write_csv_result(FILE *csv, const benchmark_result_t *result)
{
    return fprintf(csv, "%zu,%zu,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%s,%s,%s\n",
                   result->message_size, result->iterations,
                   result->average_rtt_ms, result->median_rtt_ms,
                   result->p95_rtt_ms, result->minimum_rtt_ms,
                   result->maximum_rtt_ms, result->throughput_mb_s,
                   result->client_tcp_nodelay ? "true" : "false",
                   result->server_tcp_nodelay ? "true" : "false",
                   result->split_writes ? "true" : "false") < 0
               ? -1
               : 0;
}

/* Connect, apply the client socket option, read the server greeting, and
 * only then open the CSV, so a failed connection never overwrites an
 * earlier result file. */
static int
session_open(client_session_t *session, const char *host, const char *port,
             int tcp_nodelay, const char *csv_path)
{
    session->fd = -1;
    session->csv = NULL;

    session->fd = connect_to_host(host, port);
    if (session->fd < 0) {
        if (session->fd != TINYPING_RESOLVE_FAILED) {
            perror("client: connect");
        }
        return -1;
    }
    if (set_tcp_nodelay(session->fd, tcp_nodelay) != 0) {
        perror("client: TCP_NODELAY");
        return -1;
    }
    if (receive_server_configuration(session->fd,
                                     &session->server_tcp_nodelay) != 0) {
        perror("client: server configuration handshake");
        return -1;
    }
    if (csv_path != NULL) {
        session->csv = fopen(csv_path, "w");
        if (session->csv == NULL) {
            perror("client: open CSV");
            return -1;
        }
        if (write_csv_header(session->csv) != 0) {
            perror("client: write CSV header");
            return -1;
        }
    }
    return 0;
}

static int
session_close(client_session_t *session, const char *csv_path, int status)
{
    if (session->fd >= 0 && close(session->fd) != 0) {
        perror("client: close");
        status = -1;
    }
    if (session->csv != NULL) {
        if (fflush(session->csv) != 0) {
            perror("client: flush CSV");
            status = -1;
        }
        if (fclose(session->csv) != 0) {
            perror("client: close CSV");
            status = -1;
        }
        /* Do not leave a truncated result file that looks valid. */
        if (status != 0 && remove(csv_path) == 0) {
            fprintf(stderr, "client: removed incomplete CSV %s\n", csv_path);
        }
    }
    return status;
}

static int
run_one_size(client_session_t *session, size_t message_size,
             size_t iterations, int tcp_nodelay, int split_writes)
{
    benchmark_result_t result;

    if (run_benchmark(session->fd, message_size, iterations, tcp_nodelay,
                      session->server_tcp_nodelay, split_writes,
                      &result) != 0) {
        perror("client: benchmark exchange");
        return -1;
    }
    print_benchmark_result(&result);
    if (session->csv != NULL && write_csv_result(session->csv, &result) != 0) {
        perror("client: write CSV result");
        return -1;
    }
    return 0;
}

int
client_run(const char *host, const char *port,
           const client_options_t *options)
{
    client_session_t session;
    int status = -1;

    if (session_open(&session, host, port, options->tcp_nodelay,
                     options->csv_path) == 0) {
        printf("Connected to %s:%s\n", host, port);
        status = run_one_size(&session, options->message_size,
                              options->iterations, options->tcp_nodelay,
                              options->split_writes);
    }
    return session_close(&session, options->csv_path, status);
}

int
client_sweep(const char *host, const char *port,
             const client_options_t *options)
{
    client_session_t session;
    size_t message_size;
    int status = -1;

    if (session_open(&session, host, port, options->tcp_nodelay,
                     options->csv_path) != 0) {
        return session_close(&session, options->csv_path, -1);
    }

    printf("Connected to %s:%s (client TCP_NODELAY %s, server TCP_NODELAY "
           "%s, %s writes); writing sweep results to %s\n",
           host, port, options->tcp_nodelay ? "enabled" : "disabled",
           session.server_tcp_nodelay ? "enabled" : "disabled",
           options->split_writes ? "split" : "single", options->csv_path);
    for (message_size = 1; message_size <= SWEEP_MAX_MESSAGE_SIZE;
         message_size *= 2) {
        if (run_one_size(&session, message_size, options->iterations,
                         options->tcp_nodelay, options->split_writes) != 0) {
            return session_close(&session, options->csv_path, -1);
        }
    }
    status = session_close(&session, options->csv_path, 0);
    if (status == 0) {
        printf("Sweep complete: %s\n", options->csv_path);
    }
    return status;
}
