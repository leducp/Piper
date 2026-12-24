#!/usr/bin/env python3
"""Plot the CSV of filter_demo, am_radio or pid_demo, one row per probe.

Usage:
    ./build/examples/filter_demo/filter_demo              # writes ./filter_demo.csv
    python examples/common/plot.py filter_demo.csv        # writes ./filter_demo.png

Each row shows the time series and its spectrum. A CSV with a `profile`
column (pid_demo) shows the time series only, shaded by profile: the
spectrum of a step response says little.
"""
import argparse
import csv
import os
import sys

# Pin the non-interactive Agg backend before pyplot probes Tk/Qt.
os.environ.setdefault("MPLBACKEND", "Agg")

import numpy as np
import matplotlib.pyplot as plt

PROFILE_SHADES = ["#dbe4ff", "#ffd6d6", "#d6f0d6", "#fff0c8"]


def load(path):
    """Columns of the CSV by name."""
    with open(path, newline="") as f:
        reader = csv.reader(f)
        header = next(reader)
        rows = [[float(x) for x in row] for row in reader]
    if not rows:
        sys.exit(f"plot: {path} has no samples")
    if header[:2] != ["tick", "t"]:
        sys.exit(f"plot: unexpected header {header!r}")
    return dict(zip(header, np.array(rows).T))


def shade_profiles(ax, t, profile):
    starts = [0, *(np.flatnonzero(np.diff(profile)) + 1)]
    ends = [*starts[1:], len(profile)]
    labelled = set()
    for start, end in zip(starts, ends):
        index = int(profile[start])
        label = None
        if index not in labelled:
            label = f"profile {index}"
            labelled.add(index)
        ax.axvspan(t[start], t[end - 1], color=PROFILE_SHADES[index % len(PROFILE_SHADES)],
                   alpha=0.5, label=label, zorder=0)


def plot_spectrum(ax, name, t, y):
    freqs = np.fft.rfftfreq(len(t), d=float(t[1] - t[0]))
    mag = np.abs(np.fft.rfft(y)) / len(t) * 2.0
    peak = float(mag.max())
    ax.set_xlabel("f [Hz]")
    ax.set_ylabel(f"|{name}|")
    ax.set_title(f"{name} (FFT)")
    ax.grid(True, alpha=0.3, which="both")
    if peak > 0.0:
        # The markers make peaks of a single bin visible.
        ax.semilogy(freqs, mag, lw=0.6, marker=".", markersize=2.5)
        ax.set_ylim(peak * 1e-4, peak * 1.5)
    else:
        ax.plot(freqs, mag, lw=0.6)
        ax.set_ylim(-1.0, 1.0)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("csv", help="path to the CSV")
    ap.add_argument("-o", "--out", help="output PNG path (default: <csv>.png)")
    args = ap.parse_args()
    out = args.out or os.path.splitext(args.csv)[0] + ".png"

    probes = load(args.csv)
    probes.pop("tick")
    t = probes.pop("t")
    profile = probes.pop("profile", None)
    if not probes:
        sys.exit(f"plot: {args.csv} has no probe columns")

    columns = 2
    if profile is not None:
        columns = 1
    fig, axes = plt.subplots(len(probes), columns, figsize=(11, 3 * len(probes)), squeeze=False)
    for row, (name, y) in zip(axes, probes.items()):
        row[0].plot(t, y, lw=1.0, zorder=2)
        row[0].set_xlabel("t [s]")
        row[0].set_ylabel(name)
        row[0].grid(True, alpha=0.3)
        if profile is None:
            row[0].set_title(f"{name} (time)")
            plot_spectrum(row[1], name, t, y)
        else:
            shade_profiles(row[0], t, profile)
    if profile is not None:
        axes[0, 0].legend(loc="upper right", fontsize="x-small")

    fig.tight_layout()
    fig.savefig(out, dpi=120)
    print(f"plot: wrote {out}")


if __name__ == "__main__":
    main()
