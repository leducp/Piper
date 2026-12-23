#!/usr/bin/env python3
"""Plot multi_rate_demo CSV output: a zoomed time window and the error vs truth.

Usage:
    ./build/examples/multi_rate_demo/multi_rate_demo                # writes ./multi_rate_demo.csv
    python examples/multi_rate_demo/plot.py multi_rate_demo.csv     # writes ./multi_rate_demo.png
"""
import argparse
import csv
import os
import sys

# Pin the non-interactive Agg backend before pyplot probes Tk/Qt.
os.environ.setdefault("MPLBACKEND", "Agg")

import numpy as np
import matplotlib.pyplot as plt

WARMUP = 0.1


def load(path):
    with open(path, newline="") as f:
        reader = csv.reader(f)
        header = next(reader)
        rows = [[float(x) for x in row] for row in reader]
    data = np.array(rows)
    if data.size == 0:
        sys.exit(f"plot: {path} has no samples")
    if header[:3] != ["tick", "t", "truth"]:
        sys.exit(f"plot: unexpected header {header!r}")
    t = data[:, 1]
    truth = data[:, 2]
    probes = {name: data[:, 3 + i] for i, name in enumerate(header[3:])}
    return t, truth, probes


def plot(t, truth, probes, window, out_path):
    fig, (ax_t, ax_e) = plt.subplots(2, 1, figsize=(11, 7))

    zoom = (t >= window[0]) & (t <= window[1])
    ax_t.plot(t[zoom], truth[zoom], color="black", lw=1.0, ls="--", label="truth")
    for name, y in probes.items():
        drawstyle = "default"
        if name == "probe_zoh":
            drawstyle = "steps-post"
        ax_t.plot(t[zoom], y[zoom], lw=1.0, drawstyle=drawstyle, label=name)
    ax_t.set_xlabel("t [s]")
    ax_t.set_title(f"1 kHz outputs, {window[0]:.2f}-{window[1]:.2f} s")
    ax_t.grid(True, alpha=0.3)
    ax_t.legend(loc="best", fontsize=8)

    scored = t >= WARMUP
    for name, y in probes.items():
        err = y - truth
        rms = float(np.sqrt(np.mean(err[scored] ** 2)))
        ax_e.plot(t[scored], err[scored], lw=0.7, label=f"{name} (rms {rms:.4f})")
    ax_e.set_xlabel("t [s]")
    ax_e.set_ylabel("output - truth")
    ax_e.set_title("Error vs truth")
    ax_e.grid(True, alpha=0.3)
    ax_e.legend(loc="best", fontsize=8)

    fig.tight_layout()
    fig.savefig(out_path, dpi=120)
    print(f"plot: wrote {out_path}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("csv", help="path to the multi_rate_demo CSV")
    ap.add_argument("-o", "--out", help="output PNG path (default: <csv>.png)")
    ap.add_argument("--window", type=float, nargs=2, default=(1.3, 1.7),
                    metavar=("T0", "T1"), help="zoomed time window in seconds")
    args = ap.parse_args()

    out = args.out or os.path.splitext(args.csv)[0] + ".png"
    t, truth, probes = load(args.csv)
    plot(t, truth, probes, args.window, out)


if __name__ == "__main__":
    main()
