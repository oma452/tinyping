#include "client.h"
#include "net.h"
#include "server.h"
#include "util.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_SWEEP_ITERATIONS 1000U
#define DEFAULT_CSV_PATH "tinyping_sweep.csv"

static void
usage(FILE *stream)
{
    fprintf(stream,
            "Usage:\n"
            "  tinyping server <port> [--nodelay|--no-nodelay]\n"
            "  tinyping client <host> <port> <msg_size> <iterations> "
            "[--nodelay|--no-nodelay]\n"
            "  tinyping client <host> <port> sweep [iterations] "
            "[--nodelay|--no-nodelay] [csv_path]\n"
            "  tinyping client <host> <port> sweep [iterations] "
            "[--nodelay|--no-nodelay] --csv <csv_path>\n");
}

static int
parse_nodelay_option(const char *text, int *tcp_nodelay)
{
    if (strcmp(text, "--nodelay") == 0) {
        *tcp_nodelay = 1;
        return 0;
    }
    if (strcmp(text, "--no-nodelay") == 0) {
        *tcp_nodelay = 0;
        return 0;
    }
    return -1;
}

static int
looks_like_number(const char *text)
{
    return text[0] == '-' || text[0] == '+' ||
           (text[0] >= '0' && text[0] <= '9');
}

static int
run_sweep_command(int argc, char **argv)
{
    size_t iterations = DEFAULT_SWEEP_ITERATIONS;
    int tcp_nodelay = 0;
    int iterations_set = 0;
    int nodelay_set = 0;
    const char *csv_path = DEFAULT_CSV_PATH;
    int csv_path_set = 0;
    int index;

    for (index = 5; index < argc; index++) {
        size_t parsed_iterations;

        if (strcmp(argv[index], "--nodelay") == 0 ||
            strcmp(argv[index], "--no-nodelay") == 0) {
            if (nodelay_set ||
                parse_nodelay_option(argv[index], &tcp_nodelay) != 0) {
                usage(stderr);
                return EXIT_FAILURE;
            }
            nodelay_set = 1;
            continue;
        }
        if (strcmp(argv[index], "--csv") == 0) {
            if (csv_path_set || index + 1 >= argc ||
                argv[index + 1][0] == '\0' || argv[index + 1][0] == '-') {
                usage(stderr);
                return EXIT_FAILURE;
            }
            csv_path = argv[++index];
            csv_path_set = 1;
            continue;
        }
        if (argv[index][0] == '-') {
            usage(stderr);
            return EXIT_FAILURE;
        }
        if (!iterations_set) {
            if (parse_size(argv[index], &parsed_iterations) != 0 ||
                parsed_iterations == 0) {
                usage(stderr);
                return EXIT_FAILURE;
            }
            iterations = parsed_iterations;
            iterations_set = 1;
            continue;
        }
        if (!csv_path_set && !looks_like_number(argv[index])) {
            csv_path = argv[index];
            csv_path_set = 1;
            continue;
        }
        usage(stderr);
        return EXIT_FAILURE;
    }

    return client_sweep(argv[2], argv[3], iterations, tcp_nodelay, csv_path) ==
                   0
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}

static int
run_client_command(int argc, char **argv)
{
    size_t message_size;
    size_t iterations;
    int tcp_nodelay = 0;

    if (argc >= 5 && strcmp(argv[4], "sweep") == 0) {
        return run_sweep_command(argc, argv);
    }

    if (argc < 6 || argc > 7 || parse_size(argv[4], &message_size) != 0 ||
        message_size == 0 || message_size > TINYPING_MAX_MESSAGE_SIZE ||
        parse_size(argv[5], &iterations) != 0 || iterations == 0) {
        usage(stderr);
        return EXIT_FAILURE;
    }
    if (argc == 7 && parse_nodelay_option(argv[6], &tcp_nodelay) != 0) {
        usage(stderr);
        return EXIT_FAILURE;
    }

    return client_run(argv[2], argv[3], message_size, iterations, tcp_nodelay) ==
                   0
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}

int
main(int argc, char **argv)
{
    uint16_t port;
    int server_tcp_nodelay = 0;
    struct sigaction ignore_sigpipe = {0};

    ignore_sigpipe.sa_handler = SIG_IGN;
    if (sigemptyset(&ignore_sigpipe.sa_mask) != 0 ||
        sigaction(SIGPIPE, &ignore_sigpipe, NULL) != 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    if (argc < 2) {
        usage(stderr);
        return EXIT_FAILURE;
    }

    if (strcmp(argv[1], "server") == 0) {
        if (argc < 3 || argc > 4 || parse_port(argv[2], &port) != 0 ||
            (argc == 4 &&
             parse_nodelay_option(argv[3], &server_tcp_nodelay) != 0)) {
            usage(stderr);
            return EXIT_FAILURE;
        }
        (void)port;
        return server_run(argv[2], server_tcp_nodelay) == 0 ? EXIT_SUCCESS
                                                            : EXIT_FAILURE;
    }
    if (strcmp(argv[1], "client") == 0) {
        if (argc < 4 || parse_port(argv[3], &port) != 0) {
            usage(stderr);
            return EXIT_FAILURE;
        }
        return run_client_command(argc, argv);
    }

    usage(stderr);
    return EXIT_FAILURE;
}
