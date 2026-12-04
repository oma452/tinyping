#!/usr/bin/env python3
"""Summarise results from scripts/run_study.sh with 95% confidence intervals.

Usage: python3 scripts/analyze_study.py [results/study]

Writes summary.md to the study directory. If matplotlib is installed, also
writes nagle.png and concurrency.png. Only the Python standard library is
needed for the tables.
"""

import csv
import math
import statistics
import sys
from collections import defaultdict
from pathlib import Path

# Two-sided 95% Student t critical values for 1..30 degrees of freedom.
T_95 = [12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262,
        2.228, 2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101,
        2.093, 2.086, 2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052,
        2.048, 2.045, 2.042]


def mean_ci(values):
    """Mean and half-width of the 95% confidence interval of the mean."""
    n = len(values)
    mean = statistics.fmean(values)
    if n < 2:
        return mean, float("nan")
    t = T_95[n - 2] if n - 1 <= len(T_95) else 1.960
    return mean, t * statistics.stdev(values) / math.sqrt(n)


def read_rows(path):
    with open(path, newline="") as handle:
        rows = list(csv.DictReader(handle))
    if not rows:
        sys.exit(f"error: {path} has no data rows")
    return rows


def fmt(mean, half, digits=4):
    if math.isnan(half):
        return f"{mean:.{digits}f}"
    return f"{mean:.{digits}f} ± {half:.{digits}f}"


def analyze_nagle(rows):
    groups = defaultdict(lambda: {"median": [], "p95": []})
    for row in rows:
        key = (row["client_tcp_nodelay"] == "true",
               row["split_writes"] == "true")
        groups[key]["median"].append(float(row["median_rtt_ms"]))
        groups[key]["p95"].append(float(row["p95_rtt_ms"]))

    order = [(False, False), (True, False), (False, True), (True, True)]
    lines = [
        "| Request writes | TCP_NODELAY | Trials | Median RTT (ms) | "
        "P95 RTT (ms) |",
        "| --- | --- | ---: | ---: | ---: |",
    ]
    stats = []
    for key in order:
        if key not in groups:
            continue
        nodelay, split = key
        median = mean_ci(groups[key]["median"])
        p95 = mean_ci(groups[key]["p95"])
        digits = 3 if median[0] >= 1 else 4
        lines.append(
            f"| {'split' if split else 'single'} | "
            f"{'on' if nodelay else 'off'} | {len(groups[key]['median'])} | "
            f"{fmt(*median, digits)} | {fmt(*p95, digits)} |")
        stats.append((key, median))
    return lines, stats


def analyze_concurrency(rows):
    # Total throughput is all payload moved by a batch of clients divided by
    # the batch's wall-clock time. Summing each client's own throughput would
    # overstate it when the clients do not fully overlap in time.
    per_trial = defaultdict(lambda: {"median": [], "bytes": 0.0,
                                     "seconds": None})
    for row in rows:
        key = (int(row["clients"]), int(row["trial"]))
        per_trial[key]["median"].append(float(row["median_rtt_ms"]))
        per_trial[key]["bytes"] += (2 * int(row["message_size_bytes"]) *
                                    int(row["iterations"]))
        per_trial[key]["seconds"] = int(row["batch_wall_ns"]) / 1e9

    by_clients = defaultdict(lambda: {"median": [], "throughput": []})
    for (clients, _), values in per_trial.items():
        by_clients[clients]["median"].append(
            statistics.fmean(values["median"]))
        by_clients[clients]["throughput"].append(
            values["bytes"] / values["seconds"] / 1e6)

    lines = [
        "| Concurrent clients | Trials | Median RTT per client (ms) | "
        "Total throughput (MB/s, wall clock) |",
        "| ---: | ---: | ---: | ---: |",
    ]
    stats = []
    for clients in sorted(by_clients):
        median = mean_ci(by_clients[clients]["median"])
        throughput = mean_ci(by_clients[clients]["throughput"])
        lines.append(
            f"| {clients} | {len(by_clients[clients]['median'])} | "
            f"{fmt(*median)} | {fmt(*throughput, 2)} |")
        stats.append((clients, median, throughput))
    return lines, stats


def plot(directory, nagle_stats, concurrency_stats):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("matplotlib not installed: skipping plots")
        return

    labels = [f"{'split' if s else 'single'} writes\nNODELAY "
              f"{'on' if n else 'off'}" for (n, s), _ in nagle_stats]
    means = [m for _, (m, _) in nagle_stats]
    errors = [0 if math.isnan(h) else h for _, (_, h) in nagle_stats]
    fig, ax = plt.subplots(figsize=(7, 4))
    ax.bar(labels, means, yerr=errors, capsize=4, color="#2a6fdb")
    ax.set_yscale("log")
    ax.set_ylabel("Median RTT (ms, log scale)")
    ax.set_title("Nagle's algorithm with split request writes (64 B)")
    for index, value in enumerate(means):
        ax.annotate(f"{value:.3g} ms", (index, value), ha="center",
                    va="bottom", xytext=(0, 4), textcoords="offset points",
                    fontsize=8)
    fig.tight_layout()
    fig.savefig(directory / "nagle.png", dpi=150)
    plt.close(fig)

    clients = [c for c, _, _ in concurrency_stats]
    fig, axes = plt.subplots(1, 2, figsize=(10, 3.8))
    for ax, index, ylabel in ((axes[0], 1, "Median RTT per client (ms)"),
                              (axes[1], 2, "Total throughput (MB/s)")):
        values = [stat[index][0] for stat in concurrency_stats]
        errors = [0 if math.isnan(stat[index][1]) else stat[index][1]
                  for stat in concurrency_stats]
        ax.errorbar(clients, values, yerr=errors, marker="o", capsize=4,
                    color="#2a6fdb")
        ax.set_xscale("log", base=2)
        ax.set_xticks(clients)
        ax.set_xticklabels([str(c) for c in clients])
        ax.set_xlabel("Concurrent clients")
        ax.set_ylabel(ylabel)
        ax.set_ylim(bottom=0)
        ax.grid(alpha=0.3)
    fig.suptitle("Concurrent clients (64 B messages, mean ± 95% CI)")
    fig.tight_layout()
    fig.savefig(directory / "concurrency.png", dpi=150)
    plt.close(fig)
    print(f"plots: {directory / 'nagle.png'}, {directory / 'concurrency.png'}")


def main():
    directory = Path(sys.argv[1] if len(sys.argv) > 1 else "results/study")
    nagle_lines, nagle_stats = analyze_nagle(
        read_rows(directory / "nagle.csv"))
    concurrency_lines, concurrency_stats = analyze_concurrency(
        read_rows(directory / "concurrency.csv"))

    environment = (directory / "environment.txt").read_text().strip()
    summary = "\n".join(
        ["Values are means across trials ± the half-width of the 95% "
         "confidence interval (Student t).", "",
         "**Nagle experiment**", ""] + nagle_lines +
        ["", "**Concurrency experiment**", ""] + concurrency_lines +
        ["", "**Environment**", "", "```text", environment, "```", ""])
    (directory / "summary.md").write_text(summary)
    print(summary)
    plot(directory, nagle_stats, concurrency_stats)


if __name__ == "__main__":
    main()
