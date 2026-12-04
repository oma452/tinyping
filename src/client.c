#include "client.h"

#include "benchmark.h"
#include "net.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define SWEEP_MAX_MESSAGE_SIZE (1024U * 1024U)
#define SWEEP_DEFAULT_ITERATIONS 1000U

static int
run_one_size(int fd, size_t message_size, size_t iterations,
             int client_tcp_nodelay, int server_tcp_nodelay,
             benchmark_result_t *result)
{
    if (run_benchmark(fd, message_size, iterations, client_tcp_nodelay,
                      server_tcp_nodelay, result) != 0) {
        perror("client: benchmark exchange");
        return -1;
    }
    print_benchmark_result(result);
    return 0;
}

int
client_run(const char *host, const char *port, size_t message_size,
           size_t iterations, int tcp_nodelay)
{
    benchmark_result_t result;
    int server_tcp_nodelay;
    int fd = connect_to_host(host, port);

    if (fd < 0) {
        if (fd != TINYPING_RESOLVE_FAILED) {
            perror("client: connect");
        }
        return -1;
    }
    if (set_tcp_nodelay(fd, tcp_nodelay) != 0) {
        perror("client: TCP_NODELAY");
        (void)close(fd);
        return -1;
    }
    if (receive_server_configuration(fd, &server_tcp_nodelay) != 0) {
        perror("client: server configuration handshake");
        (void)close(fd);
        return -1;
    }

    printf("Connected to %s:%s\n", host, port);
    if (run_one_size(fd, message_size, iterations, tcp_nodelay,
                     server_tcp_nodelay, &result) != 0) {
        (void)close(fd);
        return -1;
    }

    if (close(fd) != 0) {
        perror("client: close");
        return -1;
    }
    return 0;
}

static int
write_csv_header(FILE *csv)
{
    return fprintf(csv,
                   "message_size_bytes,iterations,average_rtt_ms,"
                   "median_rtt_ms,p95_rtt_ms,min_rtt_ms,max_rtt_ms,"
                   "throughput_mb_s,client_tcp_nodelay,"
                   "server_tcp_nodelay\n") < 0
               ? -1
               : 0;
}

static int
write_csv_result(FILE *csv, const benchmark_result_t *result)
{
    return fprintf(csv, "%zu,%zu,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%s,%s\n",
                   result->message_size, result->iterations,
                   result->average_rtt_ms, result->median_rtt_ms,
                   result->p95_rtt_ms, result->minimum_rtt_ms,
                   result->maximum_rtt_ms, result->throughput_mb_s,
                   result->client_tcp_nodelay ? "true" : "false",
                   result->server_tcp_nodelay ? "true" : "false") < 0
               ? -1
               : 0;
}

int
client_sweep(const char *host, const char *port, size_t iterations,
             int tcp_nodelay, const char *csv_path)
{
    FILE *csv = NULL;
    int fd = -1;
    int server_tcp_nodelay;
    size_t message_size;
    int status = -1;

    fd = connect_to_host(host, port);
    if (fd < 0) {
        if (fd != TINYPING_RESOLVE_FAILED) {
            perror("client: connect");
        }
        goto cleanup;
    }
    if (set_tcp_nodelay(fd, tcp_nodelay) != 0) {
        perror("client: TCP_NODELAY");
        goto cleanup;
    }
    if (receive_server_configuration(fd, &server_tcp_nodelay) != 0) {
        perror("client: server configuration handshake");
        goto cleanup;
    }

    /* Open the CSV only once the server is reachable, so a failed connection
     * never overwrites results from an earlier run. */
    csv = fopen(csv_path, "w");
    if (csv == NULL) {
        perror("client: open CSV");
        goto cleanup;
    }
    if (write_csv_header(csv) != 0) {
        perror("client: write CSV header");
        goto cleanup;
    }

    printf("Connected to %s:%s (client TCP_NODELAY %s, server TCP_NODELAY "
           "%s); writing sweep results to %s\n",
           host, port, tcp_nodelay ? "enabled" : "disabled",
           server_tcp_nodelay ? "enabled" : "disabled", csv_path);
    for (message_size = 1; message_size <= SWEEP_MAX_MESSAGE_SIZE;
         message_size *= 2) {
        benchmark_result_t result;

        if (run_one_size(fd, message_size, iterations, tcp_nodelay,
                         server_tcp_nodelay, &result) != 0) {
            goto cleanup;
        }
        if (write_csv_result(csv, &result) != 0) {
            perror("client: write sweep result");
            goto cleanup;
        }
    }
    if (fflush(csv) != 0) {
        perror("client: flush CSV");
        goto cleanup;
    }
    printf("Sweep complete: %s\n", csv_path);
    status = 0;

cleanup:
    if (fd >= 0 && close(fd) != 0) {
        perror("client: close");
        status = -1;
    }
    if (csv != NULL) {
        if (fclose(csv) != 0) {
            perror("client: close CSV");
            status = -1;
        }
        /* Do not leave a truncated sweep that looks like valid results. */
        if (status != 0 && remove(csv_path) == 0) {
            fprintf(stderr, "client: removed incomplete CSV %s\n", csv_path);
        }
    }
    return status;
}
