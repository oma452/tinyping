#!/bin/sh
# Repeated experiments with tinyping, for results with confidence intervals.
#
#   ./scripts/run_study.sh [--host HOST] [--port PORT] [--trials N]
#
# Without --host, the script starts a server on this machine (loopback).
# With --host, it measures against a server you have already started on
# another machine with:   ./tinyping server PORT
#
# Experiments (64-byte messages):
#   nagle        TCP_NODELAY off/on x single/split request writes, N trials
#   concurrency  1, 2, 4 and 8 clients at once, N trials
#
# Output in results/study/: environment.txt, nagle.csv, concurrency.csv.
# Then run:  python3 scripts/analyze_study.py results/study
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

host=
port=5000
trials=10
size=64
iterations=2000
split_iterations=200
concurrency_iterations=2000

while [ $# -gt 0 ]; do
    case "$1" in
    --host) host=$2; shift 2 ;;
    --port) port=$2; shift 2 ;;
    --trials) trials=$2; shift 2 ;;
    *)
        echo "usage: $0 [--host HOST] [--port PORT] [--trials N]" >&2
        exit 2
        ;;
    esac
done
case "$trials" in
'' | *[!0-9]* | 0) echo "--trials must be a positive integer" >&2; exit 2 ;;
esac

out=results/study
tmp=$(mktemp -d)
server_pid=

cleanup() {
    if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

make >/dev/null
mkdir -p "$out"

if [ -z "$host" ]; then
    target=127.0.0.1
    mode="loopback (client and server on this machine)"
    ./tinyping server "$port" >"$tmp/server.log" 2>&1 &
    server_pid=$!
    attempt=0
    while ! grep -q "listening on port" "$tmp/server.log"; do
        attempt=$((attempt + 1))
        if [ "$attempt" -ge 50 ]; then
            cat "$tmp/server.log" >&2
            echo "server did not start on port $port" >&2
            exit 1
        fi
        sleep 0.1
    done
else
    target=$host
    mode="remote server at $host"
    if ! ./tinyping client "$target" "$port" 1 1 >/dev/null; then
        echo "cannot reach a tinyping server at $target:$port" >&2
        echo "start one there with: ./tinyping server $port" >&2
        exit 1
    fi
fi

{
    echo "date: $(date -u '+%Y-%m-%d %H:%M UTC')"
    echo "mode: $mode"
    echo "client kernel: $(uname -srm)"
    echo "compiler: $(gcc --version | head -n 1)"
    if [ -r /proc/cpuinfo ]; then
        echo "client cpu: $(sed -n 's/^model name[[:space:]]*: //p' /proc/cpuinfo | head -n 1)"
    fi
    echo "online cpus: $(getconf _NPROCESSORS_ONLN 2>/dev/null || echo unknown)"
    if grep -qi microsoft /proc/version 2>/dev/null; then
        echo "note: client running under WSL"
    fi
    echo "trials: $trials; message size: $size B"
    echo "iterations: $iterations (single writes), $split_iterations (split writes), $concurrency_iterations per concurrent client"
} >"$out/environment.txt"

header="trial,clients,client_id,$(./tinyping client "$target" "$port" 1 1 \
    --csv "$tmp/h.csv" >/dev/null && head -n 1 "$tmp/h.csv")"

# One client run; appends its CSV row with trial, clients and client id.
run_client() { # trial clients client_id outfile args...
    t=$1 k=$2 c=$3 dest=$4
    shift 4
    ./tinyping client "$target" "$port" "$size" "$@" \
        --csv "$tmp/run_${k}_${c}.csv" >/dev/null
    tail -n 1 "$tmp/run_${k}_${c}.csv" | sed "s/^/$t,$k,$c,/" >>"$dest"
}

echo "$header" >"$out/nagle.csv"
t=1
while [ "$t" -le "$trials" ]; do
    echo "nagle: trial $t of $trials" >&2
    for nodelay in --no-nodelay --nodelay; do
        run_client "$t" 1 1 "$out/nagle.csv" "$iterations" "$nodelay"
        run_client "$t" 1 1 "$out/nagle.csv" "$split_iterations" "$nodelay" \
            --split-writes
    done
    t=$((t + 1))
done

# batch_wall_ns: wall-clock time from starting the first client of a batch
# to the last one finishing, used for total throughput.
echo "$header,batch_wall_ns" >"$out/concurrency.csv"
t=1
while [ "$t" -le "$trials" ]; do
    echo "concurrency: trial $t of $trials" >&2
    for k in 1 2 4 8; do
        pids=
        batch_start=$(date +%s%N)
        c=1
        while [ "$c" -le "$k" ]; do
            run_client "$t" "$k" "$c" "$tmp/part_$c.csv" \
                "$concurrency_iterations" &
            pids="$pids $!"
            c=$((c + 1))
        done
        for pid in $pids; do
            wait "$pid"
        done
        batch_ns=$(($(date +%s%N) - batch_start))
        c=1
        while [ "$c" -le "$k" ]; do
            sed "s/\$/,$batch_ns/" "$tmp/part_$c.csv" >>"$out/concurrency.csv"
            rm -f "$tmp/part_$c.csv"
            c=$((c + 1))
        done
    done
    t=$((t + 1))
done

echo "Saved in $out/." >&2
echo "Next: python3 scripts/analyze_study.py $out" >&2
