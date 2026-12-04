#!/bin/sh
# Run the standard tinyping experiments on this machine and record the
# environment next to the results. Needs Linux (or WSL on Windows) with GCC.
#
#   ./scripts/run_benchmarks.sh [port] [iterations]
#
# Output goes to results/: environment.txt, summary.md (a Markdown table to
# paste into the README), sweep_nodelay_off.csv and sweep_nodelay_on.csv.
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

port=${1:-5000}
iterations=${2:-20000}
sweep_iterations=1000
out=results
server_pid=

stop_server() {
    if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
        server_pid=
    fi
}
trap stop_server EXIT HUP INT TERM

start_server() {
    stop_server
    ./tinyping server "$port" "$1" >"$out/server.log" 2>&1 &
    server_pid=$!
    attempt=0
    while ! grep -q "listening on port" "$out/server.log"; do
        attempt=$((attempt + 1))
        if [ "$attempt" -ge 50 ]; then
            cat "$out/server.log" >&2
            echo "server did not start on port $port" >&2
            exit 1
        fi
        sleep 0.1
    done
}

value() {
    sed -n "s/^$1: *\([0-9.]*\).*/\1/p" "$2"
}

make clean >/dev/null
make >/dev/null
mkdir -p "$out"

{
    echo "date: $(date -u '+%Y-%m-%d %H:%M UTC')"
    echo "kernel: $(uname -srm)"
    echo "compiler: $(gcc --version | head -n 1)"
    if [ -r /proc/cpuinfo ]; then
        echo "cpu: $(sed -n 's/^model name[[:space:]]*: //p' /proc/cpuinfo | head -n 1)"
    fi
    echo "online cpus: $(getconf _NPROCESSORS_ONLN 2>/dev/null || echo unknown)"
    if grep -qi microsoft /proc/version 2>/dev/null; then
        echo "note: running under WSL"
    fi
    echo "iterations per run: $iterations"
} >"$out/environment.txt"

{
    echo "| TCP_NODELAY | Message size | Iterations | Average RTT | Median RTT | P95 RTT | Min RTT | Max RTT | Throughput |"
    echo "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"
} >"$out/summary.md"

for setting in no-nodelay nodelay; do
    start_server "--$setting"
    label=Disabled
    [ "$setting" = nodelay ] && label=Enabled
    for size in 1 64; do
        log="$out/run_${setting}_${size}.txt"
        ./tinyping client 127.0.0.1 "$port" "$size" "$iterations" \
            "--$setting" >"$log"
        printf '| %s | %s B | %s | %s ms | %s ms | %s ms | %s ms | %s ms | %s MB/s |\n' \
            "$label" "$size" "$iterations" \
            "$(value 'Average RTT' "$log")" "$(value 'Median RTT' "$log")" \
            "$(value '95th percentile RTT' "$log")" \
            "$(value 'Minimum RTT' "$log")" "$(value 'Maximum RTT' "$log")" \
            "$(value 'Bidirectional payload' "$log")" >>"$out/summary.md"
    done
    suffix=off
    [ "$setting" = nodelay ] && suffix=on
    ./tinyping client 127.0.0.1 "$port" sweep "$sweep_iterations" \
        "--$setting" --csv "$out/sweep_nodelay_$suffix.csv" >/dev/null
done
stop_server

echo "Environment:"
cat "$out/environment.txt"
echo
cat "$out/summary.md"
echo
echo "Saved in $out/. Paste summary.md and environment.txt into the README."
