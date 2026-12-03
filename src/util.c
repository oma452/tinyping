#include "util.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <time.h>

int
parse_size(const char *text, size_t *value)
{
    char *end = NULL;
    unsigned long long parsed;

    if (text == NULL || text[0] == '\0' || text[0] == '-') {
        return -1;
    }

    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed > SIZE_MAX) {
        return -1;
    }

    *value = (size_t)parsed;
    return 0;
}

int
parse_port(const char *text, uint16_t *port)
{
    size_t parsed;

    if (parse_size(text, &parsed) != 0 || parsed == 0 || parsed > 65535) {
        return -1;
    }

    *port = (uint16_t)parsed;
    return 0;
}

uint64_t
monotonic_nanoseconds(void)
{
    struct timespec time_value;

    if (clock_gettime(CLOCK_MONOTONIC, &time_value) != 0) {
        return 0;
    }

    return (uint64_t)time_value.tv_sec * UINT64_C(1000000000) +
           (uint64_t)time_value.tv_nsec;
}
