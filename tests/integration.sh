#!/bin/sh
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

port=$((30000 + ($$ % 20000)))
server_log=$(mktemp)
invalid_csv_path="${TMPDIR:-/tmp}/tinyping-invalid-iterations-$$"
server_pid=

stop_server() {
    if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
        server_pid=
    fi
}

cleanup() {
    stop_server
    rm -f "$server_log" tinyping_sweep.csv "$invalid_csv_path"
}
trap cleanup EXIT HUP INT TERM

if ./tinyping 2>/dev/null; then
    echo "invalid command unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping server 0 2>/dev/null; then
    echo "invalid port unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 65536 1 1 2>/dev/null; then
    echo "out-of-range port unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 1 0 1 2>/dev/null; then
    echo "zero-sized message unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" 1 1 2>/dev/null; then
    echo "connection to unavailable server unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep not-a-number --csv \
    "$invalid_csv_path" 2>/dev/null; then
    echo "invalid sweep iterations unexpectedly succeeded" >&2
    exit 1
fi
if [ -e "$invalid_csv_path" ]; then
    echo "invalid sweep iterations were interpreted as a CSV path" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep 0 2>/dev/null; then
    echo "zero sweep iterations unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep 10 20 2>/dev/null; then
    echo "extra numeric sweep argument unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep 10 --nodelay --no-nodelay \
    2>/dev/null; then
    echo "conflicting sweep options unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep 10 --csv 2>/dev/null; then
    echo "missing sweep CSV path unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" sweep 10 --csv --nodelay \
    2>/dev/null; then
    echo "sweep option was interpreted as a CSV path" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" 16777217 1 2>/dev/null; then
    echo "message above the maximum unexpectedly succeeded" >&2
    exit 1
fi

./tinyping server "$port" >"$server_log" 2>&1 &
server_pid=$!
attempt=0
while ! grep -q "listening on port" "$server_log"; do
    attempt=$((attempt + 1))
    if [ "$attempt" -ge 50 ]; then
        cat "$server_log" >&2
        echo "server did not start" >&2
        exit 1
    fi
    sleep 0.1
done

./tinyping client 127.0.0.1 "$port" 1 4 --nodelay >/dev/null
./tinyping client 127.0.0.1 "$port" 1048576 3 --no-nodelay >/dev/null
./tinyping client 127.0.0.1 "$port" sweep 2 --nodelay tinyping_sweep.csv \
    >/dev/null
test "$(wc -l < tinyping_sweep.csv)" -eq 22
grep -q '^1,2,' tinyping_sweep.csv
grep -q '^1048576,2,' tinyping_sweep.csv
grep -q 'client_tcp_nodelay,server_tcp_nodelay$' tinyping_sweep.csv
grep -q ',true,false$' tinyping_sweep.csv
./tinyping client 127.0.0.1 "$port" sweep 1 --no-nodelay --csv \
    tinyping_sweep.csv >/dev/null
grep -q ',false,false$' tinyping_sweep.csv

python3 - "$port" <<'PY'
import socket
import struct
import sys

with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=2) as s:
    greeting = b""
    while len(greeting) < 5:
        part = s.recv(5 - len(greeting))
        if not part:
            raise SystemExit("server closed before configuration handshake")
        greeting += part
    if greeting != b"TPNG\x00":
        raise SystemExit(f"unexpected server greeting: {greeting!r}")
    s.sendall(struct.pack("!I", 16 * 1024 * 1024 + 1))
    if s.recv(1) != b"":
        raise SystemExit("server did not reject oversized frame")
PY

stop_server
: >"$server_log"
./tinyping server "$port" --nodelay >"$server_log" 2>&1 &
server_pid=$!
attempt=0
while ! grep -q "listening on port" "$server_log"; do
    attempt=$((attempt + 1))
    if [ "$attempt" -ge 50 ]; then
        cat "$server_log" >&2
        echo "TCP_NODELAY server did not start" >&2
        exit 1
    fi
    sleep 0.1
done
./tinyping client 127.0.0.1 "$port" sweep 1 --no-nodelay --csv \
    tinyping_sweep.csv >/dev/null
grep -q ',false,true$' tinyping_sweep.csv

echo "integration tests passed"
