# tinyping

`tinyping` is a small C11 TCP ping-pong benchmark for measuring message
round-trip latency and application payload throughput between two processes.
It is intended for systems-programming and distributed-systems experiments,
not as a replacement for a production network benchmark suite.

## Motivation and objectives

The project demonstrates POSIX TCP socket programming, stream framing, robust
partial-transfer handling, monotonic timing, percentile calculations,
resource cleanup, and repeatable benchmark sweeps. It deliberately uses a
single client connection and no threads so that the measurements and code
remain straightforward to inspect.

## Architecture

The client sends a four-byte network-byte-order length followed by the message
payload. The server reads each complete frame and echoes the header and payload.
Length framing is necessary because TCP is a byte stream and does not preserve
application message boundaries. Each response is checked against the sent
message. Both endpoints use `send_all()` and `recv_all()` to handle short
transfers and interrupted system calls. After accepting a connection, the
server applies its configured TCP_NODELAY value and sends a small `TPNG`
configuration greeting; the client applies its own setting before reading the
greeting. Results therefore report the actual settings on both sockets.

The client performs up to 100 warm-up exchanges (capped at the requested
iteration count), then times each measured round trip with
`clock_gettime(CLOCK_MONOTONIC)`. Warm-up exchanges are excluded from all
reported metrics. The server handles clients sequentially and continues
accepting connections after a client disconnects.

### Directory structure

```text
include/                 Public module interfaces
src/main.c               CLI parsing and dispatch
src/server.c             TCP listener and echo protocol
src/client.c             Connection setup and sweep/CSV handling
src/net.c                Socket transfer and connection utilities
src/benchmark.c          Warm-up, timing, statistics, and output
src/util.c               Numeric parsing and monotonic clock helper
tests/test_network.c     Partial-transfer and disconnect tests
tests/integration.sh     End-to-end CLI and localhost tests
scripts/plot_results.py  CSV validation and PNG plots
Makefile                 Build, test, sanitizer, and cleanup targets
```

## Technologies

- C11, GCC, POSIX TCP sockets, and `clock_gettime(CLOCK_MONOTONIC)`
- GNU Make; default flags are `-Wall -Wextra -Wpedantic -O2`
- Python 3, pandas, and matplotlib for optional plot generation

## Build and run

```sh
make
```

Start the server in one terminal:

```sh
./tinyping server 5000
```

Enable TCP_NODELAY on accepted server sockets with:

```sh
./tinyping server 5000 --nodelay
```

Server and client TCP_NODELAY are disabled by default, preserving the existing
commands. The optional server setting is `--nodelay` or `--no-nodelay`.

Run a client in another terminal:

```sh
./tinyping client 127.0.0.1 5000 64 10000
```

The client arguments are host, port, message size in bytes, and measured
iterations. Message sizes must be between 1 byte and 16 MiB; the server rejects
zero-length and larger incoming frames. The sweep uses powers of two from
1 byte through 1 MiB. The server accepts a single numeric port from 1 through
65535.

### TCP_NODELAY experiment

`TCP_NODELAY` is disabled by default on both endpoints. Client and server
settings are independently configurable. Compare the client setting with
Nagle's algorithm bypassed:

```sh
./tinyping server 5000 --no-nodelay
./tinyping client localhost 5000 1 10000 --no-nodelay
./tinyping server 5000 --nodelay
./tinyping client localhost 5000 1 10000 --nodelay
```

The benchmark output shows both endpoint settings, and the server greeting
lets the client record the server setting in results. For meaningful
comparisons, change one endpoint setting at a time and keep host, message size,
iteration count, and system load consistent.

### Benchmark sweep and CSV

Run a sweep with the default 1000 iterations per message size:

```sh
./tinyping client localhost 5000 sweep
```

Choose the iteration count, TCP_NODELAY setting, and output CSV path
optionally:

```sh
./tinyping client localhost 5000 sweep 5000 --nodelay --csv results/sweep.csv
```

Use `--csv <path>` to specify an output path without an iteration argument.
When using the legacy positional CSV-path form, provide the iteration count
first. Invalid iteration arguments are rejected, not treated as filenames.
Conflicting or duplicate TCP_NODELAY options are rejected. The output file is
opened only after the server handshake succeeds, so an unreachable server never
overwrites earlier results; if the sweep fails part-way, the incomplete file is
removed. A completed file contains one row for each of the 21 message sizes and
these columns:

| Column | Meaning |
| --- | --- |
| `message_size_bytes` | Payload size for each request and response |
| `iterations` | Number of measured ping-pong exchanges (warm-ups excluded) |
| `average_rtt_ms` | Mean measured request/response round-trip time |
| `median_rtt_ms` | Median round-trip time |
| `p95_rtt_ms` | Nearest-rank 95th percentile round-trip time |
| `min_rtt_ms`, `max_rtt_ms` | Minimum and maximum round-trip time |
| `throughput_mb_s` | Bidirectional application payload throughput in decimal MB/s |
| `client_tcp_nodelay` | `true` when enabled on the client socket |
| `server_tcp_nodelay` | `true` when enabled on the accepted server socket |

Generate plots after installing pandas and matplotlib:

```sh
python3 -m pip install pandas matplotlib
python3 scripts/plot_results.py tinyping_sweep.csv
```

The script validates required columns and numeric values, then saves
`tinyping_latency.png` and `tinyping_throughput.png`. An alternate output
prefix can be supplied with `--output-prefix`.

## Metrics and interpretation

- **Round-trip time (RTT):** elapsed monotonic time from sending one framed
  request until its complete echoed response is received.
- **Estimated one-way latency:** average RTT divided by two. This assumes a
  symmetric path and is an estimate, not a separately measured one-way delay.
- **Average:** arithmetic mean of the measured RTT samples.
- **Median:** middle RTT sample, or the mean of the two middle samples for an
  even-sized sample set.
- **P95:** nearest-rank 95th percentile of the measured RTT samples: sort the
  samples and select one-based rank `ceil(0.95 * iterations)`.
- **Throughput:** `2 * message_size_bytes * iterations / measured_elapsed_seconds`
  divided by 1,000,000. It counts application payload in both directions,
  excludes frame headers and warm-up traffic, and uses decimal MB/s. The
  elapsed interval covers the measured exchange loop.

Small messages are commonly **latency-bound**: per-exchange protocol and
scheduling costs dominate the payload transfer time. Larger messages are more
likely to be **bandwidth-bound**, where moving the payload dominates. The
transition depends on the system, network, TCP settings, and workload.

## Experimental methodology and limitations

Use a quiet machine, repeat trials, record the exact host and configuration,
and compare distributions rather than relying on one run. A localhost
benchmark exercises the TCP stack and process scheduling but does not measure
a physical network path. Loopback avoids NICs, switches, propagation delay,
and many real-network effects; results should not be generalized to remote
hosts. CPU frequency scaling, background load, kernel version, and virtualization
can also affect results.

The client times complete request/response exchanges, including the framed
protocol and userspace socket calls. Throughput is application payload
throughput rather than wire throughput. The benchmark is single-client and
single-threaded; it does not measure concurrent-client scaling.
One-way latency is estimated as half the RTT and assumes a symmetric path;
asymmetric forward and return paths make this estimate inaccurate. The client
and server must use compatible tinyping versions because the server sends the
endpoint-settings greeting before the framed echo exchanges.

## Tests and memory safety

```sh
make test
make sanitize
```

The test target exercises multi-megabyte partial transfers, clean and truncated
disconnect detection, invalid arguments and ports, refused connections, one-byte
and 1 MiB messages, oversized-frame rejection, endpoint setting handshakes,
invalid and conflicting sweep options, multiple iterations, and a complete CSV
sweep. The sanitizer target rebuilds and runs the same tests with
AddressSanitizer and UndefinedBehaviorSanitizer, then cleans up so a later
`make` does not reuse instrumented binaries for benchmarking. If installed, Valgrind can also
be used:

```sh
valgrind --leak-check=full --error-exitcode=1 ./tinyping client localhost 5000 64 100
```

GitHub Actions runs a Linux/GCC build with the project's warning flags,
`make test`, and the sanitizer target on pushes and pull requests.

## Verified localhost results

Measured on 2026-12-04 in the available Linux container. These are illustrative
observations from this environment, not portable performance claims.

| TCP_NODELAY | Message size | Iterations | Average RTT | Median RTT | P95 RTT | Min RTT | Max RTT | Throughput |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Disabled | 1 B | 20,000 | 0.026548 ms | 0.027060 ms | 0.035523 ms | 0.014651 ms | 1.656285 ms | 0.075237 MB/s |
| Enabled | 1 B | 20,000 | 0.028349 ms | 0.028242 ms | 0.037085 ms | 0.014662 ms | 1.891535 ms | 0.070459 MB/s |
| Disabled | 64 B | 20,000 | 0.037042 ms | 0.035793 ms | 0.037767 ms | 0.025838 ms | 2.332151 ms | 3.452332 MB/s |
| Enabled | 64 B | 20,000 | 0.035015 ms | 0.035232 ms | 0.036885 ms | 0.013710 ms | 0.589477 ms | 3.651854 MB/s |

A separate sweep tested powers of two from 1 byte to 1 MiB, with 250 measured
iterations per size and up to 100 warm-up exchanges per size. It measured
0.036832 ms average RTT at 1 byte and 0.636806 ms at 1 MiB with TCP_NODELAY
disabled. The environment reported Linux 6.12.115, x86_64, GCC 13.3.0, an AMD
EPYC 9V74 CPU model, and two online processors. The latency and throughput plots
were generated from this sweep as `results/localhost_latency.png` and
`results/localhost_throughput.png`; generated result files are excluded from
version control.

No separate remote host was available, so these runs compare TCP_NODELAY
settings on loopback only. They do not provide a remote-network comparison.

## Future improvements

- Support repeated result files and richer environment metadata.
- Add concurrent-client experiments without changing the current baseline.
- Compare TCP with other transports and integrate with external profiling tools.

## Acknowledgment

GitHub Copilot assisted with the design, implementation, tests, and
documentation of this project. The code and measurements should be reviewed
and independently validated before use in research.
