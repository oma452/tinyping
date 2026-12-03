#!/usr/bin/env python3
"""Plot latency and throughput from a tinyping sweep CSV."""

import argparse
import math
import sys
from pathlib import Path

import matplotlib.pyplot as plt
import pandas as pd


REQUIRED_COLUMNS = {
    "message_size_bytes",
    "average_rtt_ms",
    "throughput_mb_s",
}


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Plot tinyping sweep results from CSV."
    )
    parser.add_argument("csv_path", type=Path, help="Input sweep CSV file")
    parser.add_argument(
        "--output-prefix",
        type=Path,
        default=Path("tinyping"),
        help="Output filename prefix (default: tinyping)",
    )
    args = parser.parse_args()

    if not args.csv_path.is_file():
        print(f"error: CSV file does not exist: {args.csv_path}", file=sys.stderr)
        return 1

    try:
        results = pd.read_csv(args.csv_path)
    except (OSError, pd.errors.ParserError, UnicodeDecodeError) as error:
        print(f"error: could not read CSV: {error}", file=sys.stderr)
        return 1

    missing_columns = REQUIRED_COLUMNS - set(results.columns)
    if missing_columns:
        print(
            "error: CSV is missing required columns: "
            + ", ".join(sorted(missing_columns)),
            file=sys.stderr,
        )
        return 1
    if results.empty:
        print("error: CSV contains no benchmark rows", file=sys.stderr)
        return 1

    try:
        for column in REQUIRED_COLUMNS:
            results[column] = pd.to_numeric(results[column], errors="raise")
    except (TypeError, ValueError) as error:
        print(f"error: invalid numeric data in CSV: {error}", file=sys.stderr)
        return 1
    if (
        (results["message_size_bytes"] <= 0).any()
        or (results["average_rtt_ms"] <= 0).any()
        or (results["throughput_mb_s"] <= 0).any()
        or any(
            not math.isfinite(value)
            for column in REQUIRED_COLUMNS
            for value in results[column]
        )
    ):
        print("error: CSV contains values outside their valid ranges", file=sys.stderr)
        return 1

    latency_path = args.output_prefix.with_name(
        f"{args.output_prefix.name}_latency.png"
    )
    throughput_path = args.output_prefix.with_name(
        f"{args.output_prefix.name}_throughput.png"
    )

    try:
        figure, axis = plt.subplots()
        axis.plot(
            results["message_size_bytes"],
            results["average_rtt_ms"],
            marker="o",
            label="Average round-trip time",
        )
        axis.set_xscale("log", base=2)
        axis.set_yscale("log")
        axis.set_title("tinyping: message size vs average latency")
        axis.set_xlabel("Message size (bytes)")
        axis.set_ylabel("Average round-trip time (ms)")
        axis.grid(True, which="both", linestyle="--", alpha=0.5)
        axis.legend()
        figure.tight_layout()
        figure.savefig(latency_path, dpi=150)
        plt.close(figure)

        figure, axis = plt.subplots()
        axis.plot(
            results["message_size_bytes"],
            results["throughput_mb_s"],
            marker="o",
            label="Bidirectional payload throughput",
        )
        axis.set_xscale("log", base=2)
        axis.set_yscale("log")
        axis.set_title("tinyping: message size vs throughput")
        axis.set_xlabel("Message size (bytes)")
        axis.set_ylabel("Bidirectional payload throughput (decimal MB/s)")
        axis.grid(True, which="both", linestyle="--", alpha=0.5)
        axis.legend()
        figure.tight_layout()
        figure.savefig(throughput_path, dpi=150)
        plt.close(figure)
    except OSError as error:
        print(f"error: could not save plots: {error}", file=sys.stderr)
        return 1

    print(f"Saved {latency_path} and {throughput_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
