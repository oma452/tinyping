#ifndef TINYPING_UTIL_H
#define TINYPING_UTIL_H

#include <stddef.h>
#include <stdint.h>

int parse_size(const char *text, size_t *value);
int parse_port(const char *text, uint16_t *port);
uint64_t monotonic_nanoseconds(void);

#endif
