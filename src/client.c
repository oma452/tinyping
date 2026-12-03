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
             int tcp_nodelay, benchmark_result_t *result)
{
    if (run_benchmark(fd, message_size, iterations, tcp_nodelay, result) != 0) {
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
    int fd = connect_to_host(host, port);

    if (fd < 0) {
        perror("client: connect");
        return -1;
    }
    if (set_tcp_nodelay(fd, tcp_nodelay) != 0) {
        perror("client: TCP_NODELAY");
        (void)close(fd);
        return -1;
    }

    printf("Connected to %s:%s\n", host, port);
    if (run_one_size(fd, message_size, iterations, tcp_nodelay, &result) != 0) {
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
                   "throughput_mb_s,tcp_nodelay\n") < 0
               ? -1
               : 0;
}

static int
write_csv_result(FILE *csv, const benchmark_result_t *result)
{
    return fprintf(csv, "%zu,%zu,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%s\n",
                   result->message_size, result->iterations,
                   result->average_rtt_ms, result->median_rtt_ms,
                   result->p95_rtt_ms, result->minimum_rtt_ms,
                   result->maximum_rtt_ms, result->throughput_mb_s,
                   result->tcp_nodelay ? "true" : "false") < 0
               ? -1
               : 0;
}

int
client_sweep(const char *host, const char *port, size_t iterations,
             int tcp_nodelay, const char *csv_path)
{
    FILE *csv = NULL;
    int fd = -1;
    size_t message_size;
    int status = -1;

    csv = fopen(csv_path, "w");
    if (csv == NULL) {
        perror("client: open CSV");
        return -1;
    }
    if (write_csv_header(csv) != 0) {
        perror("client: write CSV header");
        goto cleanup;
    }

    fd = connect_to_host(host, port);
    if (fd < 0) {
        perror("client: connect");
        goto cleanup;
    }
    if (set_tcp_nodelay(fd, tcp_nodelay) != 0) {
        perror("client: TCP_NODELAY");
        goto cleanup;
    }

    printf("Connected to %s:%s; writing sweep results to %s\n", host, port,
           csv_path);
    for (message_size = 1; message_size <= SWEEP_MAX_MESSAGE_SIZE;
         message_size *= 2) {
        benchmark_result_t result;

        if (run_one_size(fd, message_size, iterations, tcp_nodelay, &result) !=
            0) {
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
    if (fclose(csv) != 0) {
        perror("client: close CSV");
        status = -1;
    }
    return status;
}
