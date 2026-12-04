#ifndef TINYPING_BENCHMARK_H
#define TINYPING_BENCHMARK_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    size_t message_size;
    size_t iterations;
    int client_tcp_nodelay;
    int server_tcp_nodelay;
    int split_writes;
    double average_rtt_ms;
    double median_rtt_ms;
    double p95_rtt_ms;
    double minimum_rtt_ms;
    double maximum_rtt_ms;
    double throughput_mb_s;
} benchmark_result_t;

int run_benchmark(int fd, size_t message_size, size_t iterations,
                  int client_tcp_nodelay, int server_tcp_nodelay,
                  int split_writes, benchmark_result_t *result);
void print_benchmark_result(const benchmark_result_t *result);

#endif
