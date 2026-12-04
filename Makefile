CC = gcc
CPPFLAGS ?= -D_POSIX_C_SOURCE=200809L -Iinclude
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
LDFLAGS ?=

SOURCES := src/main.c src/server.c src/client.c src/net.c src/benchmark.c src/util.c
OBJECTS := $(SOURCES:.c=.o)
HEADERS := $(wildcard include/*.h)

.PHONY: all clean test sanitize

all: tinyping

tinyping: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS)

src/%.o: src/%.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

tests/test_network: tests/test_network.c src/net.c include/net.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ tests/test_network.c src/net.c

test: tinyping tests/test_network
	./tests/test_network
	./tests/integration.sh

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=c11 -Wall -Wextra -Wpedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" LDFLAGS="-fsanitize=address,undefined" test; \
	status=$$?; $(MAKE) clean; exit $$status

clean:
	rm -f $(OBJECTS) tinyping tests/test_network
