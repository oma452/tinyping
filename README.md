# tinyping

[![C CI](https://github.com/oma452/tinyping/actions/workflows/ci.yml/badge.svg)](https://github.com/oma452/tinyping/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

`tinyping` is a small C11 TCP ping-pong benchmark for measuring message
round-trip latency and application payload throughput between two processes.
It is intended for systems-programming and distributed-systems experiments,
not as a replacement for a production network benchmark suite.

## Highlights

- **What it does:** measures TCP round-trip latency (average, median, P95,
  min, max) and payload throughput for messages from 1 byte to 1 MiB, and
  compares Nagle's algorithm on and off (TCP_NODELAY).
- **How it is built:** POSIX sockets with length-prefixed framing, handling of
  partial sends and receives, one process per client with idle timeouts, and
  monotonic-clock timing, in about 1,000 lines of dependency-free C11.
- **Experiments:** repeated trials with 95% confidence intervals for Nagle's
  algorithm with split writes and for 1 to 8 concurrent clients, on loopback
  or between two machines.
- **How it is checked:** unit and end-to-end tests, AddressSanitizer and
  UndefinedBehaviorSanitizer runs, and GitHub Actions CI on every push.
- **What it found:** on an Intel i7-7700HQ under WSL2, splitting each request
  into two writes raised the median loopback RTT from about 0.08 ms to
  44.0 ms with Nagle's algorithm on, and TCP_NODELAY removed the stall. With a
  single write per request the setting made no measurable difference (see
  [Measured results](#measured-results)).

## Motivation and objectives

The project demonstrates POSIX TCP socket programming, stream framing, robust
partial-transfer handling, monotonic timing, percentile calculations,
resource cleanup, and repeatable benchmark sweeps. Each client uses a
single connection and no threads so that the measurements and code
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
reported metrics. The server forks one child process per accepted client, so a
slow or idle client cannot block other clients. A client that sends or reads
nothing for 60 seconds is disconnected.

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
scripts/run_benchmarks.sh  Standard experiments with environment metadata
scripts/run_study.sh       Repeated Nagle and concurrency experiments
scripts/analyze_study.py   Confidence intervals, tables, and plots for a study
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

Optional client flags, in any order after the iteration count:

| Flag | Effect |
| --- | --- |
| `--nodelay`, `--no-nodelay` | TCP_NODELAY on the client socket (default off) |
| `--split-writes` | Send each request as two writes: header, then payload |
| `--csv <path>` | Also write the result as a one-row CSV file |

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
| `split_writes` | `true` when requests were sent as two writes |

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
throughput rather than wire throughput. Each client measures one connection
from a single thread. The server can serve several clients at once, but running
clients concurrently on one machine makes them compete for CPU, so it does not
measure concurrent-client scaling.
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
invalid and conflicting sweep options, split-write requests, single-run CSV
output, idle clients alongside active ones, multiple iterations, and a complete
CSV sweep. The sanitizer target rebuilds and runs the same tests with
AddressSanitizer and UndefinedBehaviorSanitizer, then cleans up so a later
`make` does not reuse instrumented binaries for benchmarking. If installed, Valgrind can also
be used:

```sh
valgrind --leak-check=full --error-exitcode=1 ./tinyping client localhost 5000 64 100
```

GitHub Actions runs a Linux/GCC build with the project's warning flags,
`make test`, and the sanitizer target on pushes and pull requests.

## Running the experiments

Results depend heavily on the machine, so none are committed here. To produce
them on your own Linux machine (or WSL on Windows), run:

```sh
./scripts/run_benchmarks.sh            # port 5000, 20,000 iterations
./scripts/run_benchmarks.sh 5050 50000 # custom port and iteration count
```

The script rebuilds `tinyping`, starts the server itself, and compares
TCP_NODELAY disabled and enabled at 1-byte and 64-byte messages, then runs a
full sweep for each setting. It writes these files to `results/`:

- `environment.txt`: date, kernel, compiler, CPU model, CPU count, and whether
  it ran under WSL
- `summary.md`: a Markdown results table ready to paste into this README
- `sweep_nodelay_off.csv` and `sweep_nodelay_on.csv`: inputs for
  `scripts/plot_results.py`

Report results together with `environment.txt`. Runs on loopback only compare
TCP_NODELAY settings on one machine; they say nothing about a real network.

## Repeated-trial study

`scripts/run_study.sh` runs two experiments several times (10 trials by
default) so that differences can be judged against run-to-run variation:

```sh
./scripts/run_study.sh                  # loopback, 10 trials
./scripts/run_study.sh --trials 20      # more trials, tighter intervals
python3 scripts/analyze_study.py results/study
```

The analysis needs only the Python standard library for its tables
(`results/study/summary.md`); it also draws `nagle.png` and `concurrency.png`
when matplotlib is installed. Values are reported as the mean across trials
± the half-width of a 95% Student t confidence interval.

### Nagle's algorithm with split writes

With `--split-writes`, the client sends the 4-byte header and the payload in
two `send()` calls, then waits for the reply. With TCP_NODELAY off, Nagle's
algorithm holds the second write until the first is acknowledged, while the
server delays its ACK because it has nothing to send until the full request
arrives. Each exchange then stalls until the delayed-ACK timer fires, which is
roughly 40 ms on Linux. TCP_NODELAY removes the stall. With a single write per
request, as in the default mode, the setting makes little difference. The
study compares all four combinations at 64 bytes. Split-write runs use 200
iterations instead of 2,000 because each stalled exchange is slow.

### Concurrent clients

The study also runs 1, 2, 4, and 8 clients at the same time against the
forking server, each sending 64-byte messages. It reports the median RTT
averaged over clients and the total payload throughput, computed as all bytes
moved divided by the wall-clock time of the batch. Concurrent clients compete
for the same CPUs as the server, so on one machine the results describe
contention as much as scaling.

### Two machines

Loopback skips the network card and the wire. To measure a real network, run
the server on one machine and the study on another:

```sh
# On machine A (server)
./tinyping server 5000

# On machine B (client)
./scripts/run_study.sh --host <machine-A-address> --port 5000
```

Server-side TCP_NODELAY does not affect these experiments because the server
answers each request with a single write. Allow the port through any firewall
on machine A. Under WSL2, the Linux VM sits behind NAT by default, so other
machines cannot reach a server running inside it. Either use WSL2 mirrored
networking (`networkingMode=mirrored` under `[wsl2]` in
`%UserProfile%\.wslconfig`, then `wsl --shutdown`) or run the server on a
native Linux machine. A WSL2 client can reach other machines without changes.
Record both machines and the network (for example, Wi-Fi or Ethernet) with
the results.

## Measured results

Measured on 2026-12-04 with `scripts/run_benchmarks.sh` (20,000 measured
iterations per run, loopback, client and server on the same machine).

| Environment | |
| --- | --- |
| CPU | Intel Core i7-7700HQ @ 2.80GHz, 8 logical CPUs |
| OS | Windows with WSL2, kernel 6.6.87.2-microsoft-standard-WSL2, x86_64 |
| Compiler | GCC 13.3.0 (Ubuntu 24.04) |

| TCP_NODELAY | Message size | Iterations | Average RTT | Median RTT | P95 RTT | Min RTT | Max RTT | Throughput |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Disabled | 1 B | 20,000 | 0.090283 ms | 0.077416 ms | 0.158167 ms | 0.048076 ms | 0.687850 ms | 0.022136 MB/s |
| Disabled | 64 B | 20,000 | 0.088759 ms | 0.074763 ms | 0.153585 ms | 0.048614 ms | 11.084230 ms | 1.441071 MB/s |
| Enabled | 1 B | 20,000 | 0.093375 ms | 0.078928 ms | 0.157657 ms | 0.049205 ms | 12.002762 ms | 0.021402 MB/s |
| Enabled | 64 B | 20,000 | 0.088464 ms | 0.075943 ms | 0.156299 ms | 0.045689 ms | 0.629333 ms | 1.445737 MB/s |

A full sweep from 1 byte to 1 MiB (1,000 iterations per size, both endpoints
set the same way) gives this picture. The raw data is in
[`docs/data/`](docs/data/).

![Round-trip latency and throughput against message size, TCP_NODELAY off and on](docs/tinyping_sweep.png)

- **Latency-bound up to about 4 KiB:** the median RTT stays near 0.074 ms
  from 1 byte to 4 KiB, so fixed per-exchange costs dominate.
- **Bandwidth-bound for large messages:** the median RTT rises to about
  0.65 ms at 1 MiB, and throughput levels off at roughly 3,300 to 3,500 MB/s
  around 512 KiB, dipping slightly at 1 MiB.
- **TCP_NODELAY:** the two curves overlap across every size.

Observations from this single run:

- Medians differ by less than 2 µs between TCP_NODELAY settings. That fits
  how the benchmark works: each exchange waits for the full response before
  sending again, so there is never unacknowledged data for Nagle's algorithm
  to hold back. A workload that sends several small writes before reading a
  reply would be needed to show its effect.
- The two maximum values near 11 to 12 ms are single outliers; the P95 stays
  near 0.16 ms in every run. They are likely scheduling delays in the WSL2
  virtual machine or Windows host, but this run does not establish the cause.
- Repeated runs are needed before treating any difference in this table as
  real.

### Repeated-trial study

Run on 2026-12-04 with `scripts/run_study.sh` (10 trials, 64-byte messages,
loopback) on the same i7-7700HQ machine under WSL2. Values are means across
trials ± the half-width of the 95% confidence interval.

| Request writes | TCP_NODELAY | Trials | Median RTT (ms) | P95 RTT (ms) |
| --- | --- | ---: | ---: | ---: |
| single | off | 10 | 0.0780 ± 0.0029 | 0.1563 ± 0.0155 |
| single | on | 10 | 0.0763 ± 0.0011 | 0.1549 ± 0.0092 |
| split | off | 10 | 44.000 ± 0.004 | 44.426 ± 0.028 |
| split | on | 10 | 0.0860 ± 0.0167 | 0.1557 ± 0.0168 |

![Median RTT for single and split writes with TCP_NODELAY off and on](docs/study_nagle.png)

- **Nagle's algorithm plus delayed ACKs:** with split writes and TCP_NODELAY
  off, every exchange took 44.0 ms, more than 500 times the single-write RTT,
  with almost no variation between trials. That matches the Linux
  delayed-ACK timer described in [Nagle's algorithm with split
  writes](#nagles-algorithm-with-split-writes).
- **TCP_NODELAY removes the stall:** with it on, split writes ran at
  0.086 ms, close to the single-write cases.
- **No effect with single writes:** the 0.078 ms and 0.076 ms medians are
  within each other's confidence intervals.

| Concurrent clients | Trials | Median RTT per client (ms) | Total throughput (MB/s, wall clock) |
| ---: | ---: | ---: | ---: |
| 1 | 10 | 0.0750 ± 0.0011 | 1.34 ± 0.04 |
| 2 | 10 | 0.0799 ± 0.0010 | 2.62 ± 0.09 |
| 4 | 10 | 0.1069 ± 0.0020 | 4.08 ± 0.12 |
| 8 | 10 | 0.0348 ± 0.0004 | 21.35 ± 1.05 |

![Median RTT per client and total throughput for 1 to 8 concurrent clients](docs/study_concurrency.png)

- From 1 to 4 clients, total throughput grew roughly in proportion to the
  number of clients, while the median RTT per client rose from 0.075 ms to
  0.107 ms.
- With 8 clients, the median RTT fell to 0.035 ms, below the single-client
  value, and total throughput rose to about 16 times the single-client figure.
  One possible explanation is that 8 busy clients keep the machine's 8
  logical CPUs from going idle between messages, which avoids wake-up delays
  in the WSL2 virtual machine. This study does not test that explanation.
- Wall-clock throughput includes process start-up, connection setup, and
  warm-up, so it is lower than the rate implied by the RTT alone.
- A two-machine run is still to be done.

## Future improvements

- Use an event loop (epoll) server to compare with one process per client.
- Compare TCP with other transports and integrate with external profiling tools.

## License

Released under the [MIT License](LICENSE).

## Acknowledgment

tinyping was designed and built by Omar Shibl, who also wrote the tests and
ran the benchmarks. GitHub Copilot and Claude (Anthropic) assisted with parts
of the implementation, testing, and documentation. The code and measurements
should be reviewed and independently validated before use in research.
