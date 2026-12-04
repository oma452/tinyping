#!/bin/sh
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

port=$((30000 + ($$ % 20000)))
server_log=$(mktemp)
invalid_csv_path="${TMPDIR:-/tmp}/tinyping-invalid-iterations-$$"
kept_csv_path="${TMPDIR:-/tmp}/tinyping-kept-$$.csv"
single_csv_path="${TMPDIR:-/tmp}/tinyping-single-$$.csv"
client_log=$(mktemp)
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
    rm -f "$server_log" "$client_log" tinyping_sweep.csv "$invalid_csv_path" \
        "$kept_csv_path" "$single_csv_path"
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

# A sweep against an unreachable server must not overwrite earlier results.
echo "earlier,results" >"$kept_csv_path"
if ./tinyping client 127.0.0.1 "$port" sweep 1 --csv "$kept_csv_path" \
    2>/dev/null; then
    echo "sweep to unavailable server unexpectedly succeeded" >&2
    exit 1
fi
if [ "$(cat "$kept_csv_path")" != "earlier,results" ]; then
    echo "failed sweep overwrote an existing CSV" >&2
    exit 1
fi

# Unresolvable hosts should report the resolver error.
if ./tinyping client host.invalid "$port" 1 1 2>"$client_log"; then
    echo "unresolvable host unexpectedly succeeded" >&2
    exit 1
fi
if ! grep -q "cannot resolve host.invalid" "$client_log" ||
    grep -q "Invalid argument" "$client_log"; then
    cat "$client_log" >&2
    echo "unresolvable host was not reported clearly" >&2
    exit 1
fi

# A server that closes cleanly mid-benchmark must be reported as a reset,
# not as "Success" from a stale errno.
python3 - "$port" <<'PY2' &
import socket
import sys

with socket.socket() as listener:
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("127.0.0.1", int(sys.argv[1])))
    listener.listen(1)
    connection, _ = listener.accept()
    with connection:
        connection.sendall(b"TPNG\x00")
        connection.recv(64)
PY2
fake_pid=$!
attempt=0
until ./tinyping client 127.0.0.1 "$port" 8 5 >/dev/null 2>"$client_log" ||
    ! grep -q "Connection refused" "$client_log"; do
    attempt=$((attempt + 1))
    if [ "$attempt" -ge 50 ]; then
        echo "closing test server did not start" >&2
        exit 1
    fi
    sleep 0.1
done
wait "$fake_pid" || true
if ! grep -q "Connection reset" "$client_log"; then
    cat "$client_log" >&2
    echo "early server close was not reported as a reset" >&2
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

# A client that connects and then sends nothing must not block other clients.
python3 - "$port" <<'PY2' &
import socket
import sys
import time

with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=2):
    time.sleep(5)
PY2
idle_pid=$!
sleep 0.3
if ! timeout 4 ./tinyping client 127.0.0.1 "$port" 64 10 >/dev/null; then
    echo "idle client blocked another client" >&2
    exit 1
fi
kill "$idle_pid" 2>/dev/null || true
wait "$idle_pid" 2>/dev/null || true

./tinyping client 127.0.0.1 "$port" 1 4 --nodelay >/dev/null

# Single run with split writes and a CSV result file.
./tinyping client 127.0.0.1 "$port" 64 5 --split-writes --csv \
    "$single_csv_path" --nodelay >/dev/null
test "$(wc -l < "$single_csv_path")" -eq 2
grep -q '^64,5,.*,true,false,true$' "$single_csv_path"
if ./tinyping client 127.0.0.1 "$port" 64 5 --split-writes --split-writes \
    2>/dev/null; then
    echo "duplicate --split-writes unexpectedly succeeded" >&2
    exit 1
fi
if ./tinyping client 127.0.0.1 "$port" 64 5 --bogus 2>/dev/null; then
    echo "unknown client option unexpectedly succeeded" >&2
    exit 1
fi
./tinyping client 127.0.0.1 "$port" sweep 1 --split-writes --csv \
    "$single_csv_path" >/dev/null
test "$(wc -l < "$single_csv_path")" -eq 22
grep -q '^1048576,1,.*,true$' "$single_csv_path"
./tinyping client 127.0.0.1 "$port" 1048576 3 --no-nodelay >/dev/null
./tinyping client 127.0.0.1 "$port" sweep 2 --nodelay tinyping_sweep.csv \
    >/dev/null
test "$(wc -l < tinyping_sweep.csv)" -eq 22
grep -q '^1,2,' tinyping_sweep.csv
grep -q '^1048576,2,' tinyping_sweep.csv
grep -q 'client_tcp_nodelay,server_tcp_nodelay,split_writes$' tinyping_sweep.csv
grep -q ',true,false,false$' tinyping_sweep.csv
./tinyping client 127.0.0.1 "$port" sweep 1 --no-nodelay --csv \
    tinyping_sweep.csv >/dev/null
grep -q ',false,false,false$' tinyping_sweep.csv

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
grep -q ',false,true,false$' tinyping_sweep.csv

echo "integration tests passed"
