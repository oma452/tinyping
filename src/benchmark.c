#include "benchmark.h"

#include "net.h"
#include "util.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WARMUP_LIMIT 100U
#define FRAME_HEADER_SIZE sizeof(uint32_t)

static int
compare_uint64(const void *left, const void *right)
{
    uint64_t left_value = *(const uint64_t *)left;
    uint64_t right_value = *(const uint64_t *)right;

    return (left_value > right_value) - (left_value < right_value);
}

static int
exchange_message(int fd, const unsigned char *request_frame,
                 unsigned char *response_frame, size_t message_size,
                 size_t frame_size, int split_writes)
{
    uint32_t response_header;
    int receive_result;

    if (split_writes) {
        /* Header and payload in two send() calls: the write-write-read
         * pattern in which Nagle's algorithm can hold back the second
         * write until the first is acknowledged. */
        if (send_all(fd, request_frame, FRAME_HEADER_SIZE) != 0 ||
            send_all(fd, request_frame + FRAME_HEADER_SIZE, message_size) !=
                0) {
            return -1;
        }
    } else if (send_all(fd, request_frame, frame_size) != 0) {
        return -1;
    }
    receive_result = recv_all(fd, response_frame, frame_size);
    if (receive_result != 0) {
        if (receive_result == 1) {
            /* The server closed the connection before sending a response. */
            errno = ECONNRESET;
        }
        return -1;
    }
    memcpy(&response_header, response_frame, sizeof(response_header));
    if (decode_message_length(response_header) != message_size) {
        errno = EPROTO;
        return -1;
    }
    if (memcmp(request_frame + FRAME_HEADER_SIZE,
               response_frame + FRAME_HEADER_SIZE, message_size) != 0) {
        errno = EPROTO;
        return -1;
    }

    return 0;
}

int
run_benchmark(int fd, size_t message_size, size_t iterations,
              int client_tcp_nodelay, int server_tcp_nodelay,
              int split_writes, benchmark_result_t *result)
{
    unsigned char *message = NULL;
    unsigned char *response = NULL;
    uint64_t *round_trip_times = NULL;
    size_t frame_size;
    size_t warmup_iterations;
    size_t index;
    uint64_t benchmark_start;
    uint64_t benchmark_end;
    long double latency_sum = 0.0L;
    long double transferred_bytes;
    size_t p95_index;
    int status = -1;

    if (message_size == 0 || message_size > TINYPING_MAX_MESSAGE_SIZE ||
        iterations == 0 ||
        message_size > SIZE_MAX - FRAME_HEADER_SIZE || result == NULL ||
        iterations > SIZE_MAX / sizeof(*round_trip_times)) {
        errno = EINVAL;
        return -1;
    }

    frame_size = FRAME_HEADER_SIZE + message_size;
    message = malloc(frame_size);
    response = malloc(frame_size);
    round_trip_times = malloc(iterations * sizeof(*round_trip_times));
    if (message == NULL || response == NULL || round_trip_times == NULL) {
        goto cleanup;
    }

    {
        uint32_t header = encode_message_length(message_size);

        memcpy(message, &header, sizeof(header));
    }
    for (index = 0; index < message_size; index++) {
        message[FRAME_HEADER_SIZE + index] = (unsigned char)(index % 251U);
    }

    warmup_iterations = iterations < WARMUP_LIMIT ? iterations : WARMUP_LIMIT;
    for (index = 0; index < warmup_iterations; index++) {
        if (exchange_message(fd, message, response, message_size, frame_size,
                             split_writes) !=
            0) {
            goto cleanup;
        }
    }

    benchmark_start = monotonic_nanoseconds();
    if (benchmark_start == 0) {
        errno = EIO;
        goto cleanup;
    }
    for (index = 0; index < iterations; index++) {
        uint64_t start = monotonic_nanoseconds();
        uint64_t end;

        if (start == 0 ||
            exchange_message(fd, message, response, message_size, frame_size,
                             split_writes) !=
                0) {
            goto cleanup;
        }
        end = monotonic_nanoseconds();
        if (end < start) {
            errno = EIO;
            goto cleanup;
        }
        round_trip_times[index] = end - start;
    }
    benchmark_end = monotonic_nanoseconds();
    if (benchmark_end <= benchmark_start) {
        errno = EIO;
        goto cleanup;
    }

    qsort(round_trip_times, iterations, sizeof(*round_trip_times),
          compare_uint64);
    for (index = 0; index < iterations; index++) {
        latency_sum += round_trip_times[index];
    }

    result->message_size = message_size;
    result->iterations = iterations;
    result->client_tcp_nodelay = client_tcp_nodelay;
    result->server_tcp_nodelay = server_tcp_nodelay;
    result->split_writes = split_writes;
    result->average_rtt_ms =
        (double)(latency_sum / iterations / 1000000.0L);
    if (iterations % 2 == 0) {
        result->median_rtt_ms =
            (double)(((long double)round_trip_times[iterations / 2 - 1] +
                      round_trip_times[iterations / 2]) /
                     2.0L / 1000000.0L);
    } else {
        result->median_rtt_ms =
            (double)round_trip_times[iterations / 2] / 1000000.0;
    }
    p95_index = iterations - iterations / 20U - 1U;
    result->p95_rtt_ms =
        (double)round_trip_times[p95_index] / 1000000.0;
    result->minimum_rtt_ms =
        (double)round_trip_times[0] / 1000000.0;
    result->maximum_rtt_ms =
        (double)round_trip_times[iterations - 1] / 1000000.0;
    transferred_bytes = 2.0L * message_size * iterations;
    result->throughput_mb_s =
        (double)(transferred_bytes /
                 ((benchmark_end - benchmark_start) / 1000000000.0L) /
                 1000000.0L);
    status = 0;

cleanup:
    free(round_trip_times);
    free(response);
    free(message);
    return status;
}

void
print_benchmark_result(const benchmark_result_t *result)
{
    printf("Message size:          %zu bytes\n", result->message_size);
    printf("Iterations:             %zu (plus warm-up)\n", result->iterations);
    printf("Client TCP_NODELAY:     %s\n",
           result->client_tcp_nodelay ? "enabled" : "disabled");
    printf("Server TCP_NODELAY:     %s\n",
           result->server_tcp_nodelay ? "enabled" : "disabled");
    printf("Request writes:         %s\n",
           result->split_writes ? "split (header, then payload)"
                                : "single");
    printf("Average RTT:            %.6f ms\n", result->average_rtt_ms);
    printf("Estimated one-way avg:  %.6f ms (average RTT / 2)\n",
           result->average_rtt_ms / 2.0);
    printf("Median RTT:             %.6f ms\n", result->median_rtt_ms);
    printf("95th percentile RTT:    %.6f ms\n", result->p95_rtt_ms);
    printf("Minimum RTT:            %.6f ms\n", result->minimum_rtt_ms);
    printf("Maximum RTT:            %.6f ms\n", result->maximum_rtt_ms);
    printf("Bidirectional payload:  %.6f MB/s (decimal MB)\n",
           result->throughput_mb_s);
}
