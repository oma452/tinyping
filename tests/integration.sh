#!/bin/sh
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

port=$((30000 + ($$ % 20000)))
server_log=$(mktemp)
server_pid=

cleanup() {
    if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    rm -f "$server_log" tinyping_sweep.csv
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
grep -q ',true$' tinyping_sweep.csv

echo "integration tests passed"
