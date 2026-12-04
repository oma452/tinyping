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
            "[options]\n"
            "  tinyping client <host> <port> sweep [iterations] [options] "
            "[csv_path]\n"
            "\n"
            "Client options:\n"
            "  --nodelay | --no-nodelay  TCP_NODELAY on the client socket "
            "(default off)\n"
            "  --split-writes            send each request header and payload "
            "as two writes\n"
            "  --csv <path>              write results as CSV (sweep default: "
            "%s)\n",
            DEFAULT_CSV_PATH);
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

/* Parses one client option at argv[*index]. Returns 1 if it was an option,
 * 0 if it is a positional argument, and -1 on an invalid or repeated option. */
static int
parse_client_option(int argc, char **argv, int *index,
                    client_options_t *options, int *nodelay_set,
                    int *split_set, int *csv_set)
{
    const char *arg = argv[*index];

    if (strcmp(arg, "--nodelay") == 0 || strcmp(arg, "--no-nodelay") == 0) {
        if (*nodelay_set) {
            return -1;
        }
        options->tcp_nodelay = strcmp(arg, "--nodelay") == 0;
        *nodelay_set = 1;
        return 1;
    }
    if (strcmp(arg, "--split-writes") == 0) {
        if (*split_set) {
            return -1;
        }
        options->split_writes = 1;
        *split_set = 1;
        return 1;
    }
    if (strcmp(arg, "--csv") == 0) {
        if (*csv_set || *index + 1 >= argc || argv[*index + 1][0] == '\0' ||
            argv[*index + 1][0] == '-') {
            return -1;
        }
        options->csv_path = argv[++*index];
        *csv_set = 1;
        return 1;
    }
    if (arg[0] == '-') {
        return -1;
    }
    return 0;
}

static int
run_sweep_command(int argc, char **argv)
{
    client_options_t options = {0, DEFAULT_SWEEP_ITERATIONS, 0, 0,
                                DEFAULT_CSV_PATH};
    int iterations_set = 0;
    int nodelay_set = 0;
    int split_set = 0;
    int csv_set = 0;
    int index;

    for (index = 5; index < argc; index++) {
        int parsed = parse_client_option(argc, argv, &index, &options,
                                         &nodelay_set, &split_set, &csv_set);

        if (parsed < 0) {
            usage(stderr);
            return EXIT_FAILURE;
        }
        if (parsed > 0) {
            continue;
        }
        if (!iterations_set) {
            if (parse_size(argv[index], &options.iterations) != 0 ||
                options.iterations == 0) {
                usage(stderr);
                return EXIT_FAILURE;
            }
            iterations_set = 1;
            continue;
        }
        if (!csv_set && !looks_like_number(argv[index])) {
            options.csv_path = argv[index];
            csv_set = 1;
            continue;
        }
        usage(stderr);
        return EXIT_FAILURE;
    }

    return client_sweep(argv[2], argv[3], &options) == 0 ? EXIT_SUCCESS
                                                          : EXIT_FAILURE;
}

static int
run_client_command(int argc, char **argv)
{
    client_options_t options = {0, 0, 0, 0, NULL};
    int nodelay_set = 0;
    int split_set = 0;
    int csv_set = 0;
    int index;

    if (argc >= 5 && strcmp(argv[4], "sweep") == 0) {
        return run_sweep_command(argc, argv);
    }

    if (argc < 6 || parse_size(argv[4], &options.message_size) != 0 ||
        options.message_size == 0 ||
        options.message_size > TINYPING_MAX_MESSAGE_SIZE ||
        parse_size(argv[5], &options.iterations) != 0 ||
        options.iterations == 0) {
        usage(stderr);
        return EXIT_FAILURE;
    }
    for (index = 6; index < argc; index++) {
        if (parse_client_option(argc, argv, &index, &options, &nodelay_set,
                                &split_set, &csv_set) != 1) {
            usage(stderr);
            return EXIT_FAILURE;
        }
    }

    return client_run(argv[2], argv[3], &options) == 0 ? EXIT_SUCCESS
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
