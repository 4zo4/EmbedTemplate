#!/usr/bin/env python3
"""Render a 128x64 IBIS-AMI 2D eye margin CSV into a PNG contour heatmap."""
import argparse
import csv
import os
import re
import sys

try:
    import numpy as np
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
except ImportError as exc:
    sys.stderr.write(
        f"[Error] Missing visualization dependency ({exc}). "
        "Install numpy matplotlib\n"
    )
    sys.exit(1)

def load_eye_csv(csv_path):
    """Load 128x64 eye margin matrix sorted from Vref=0 (bottom) to 127 (top)."""
    rows = []
    vrefs = []
    with open(csv_path, "r", encoding="utf-8") as f:
        reader = csv.reader(f)
        header = next(reader, None)
        if not header or len(header) < 65:
            raise ValueError(f"Invalid eye CSV header in '{csv_path}'")
        for row in reader:
            if not row:
                continue
            vrefs.append(int(row[0]))
            rows.append([float(x) for x in row[1:65]])

    # Ensure ascending Vref order (0..127) for imshow(origin='lower')
    order = np.argsort(vrefs)
    vref_arr = np.array(vrefs, dtype=int)[order]
    grid = np.array(rows, dtype=float)[order, :]
    return vref_arr, grid

def format_title_from_csv(csv_path):
    """Build a descriptive chart title from '<phy>_ch<N>_<corner>_eye_heatmap.csv'."""
    stem = os.path.splitext(os.path.basename(csv_path))[0]
    m = re.match(r"^(ddr4|lpddr5)_ch(\d+)_([a-z]+)_eye_heatmap$", stem, re.IGNORECASE)
    if m:
        phy = m.group(1).lower()
        ch = m.group(2)
        corner = m.group(3).upper()
        if phy == "lpddr5":
            return f"LPDDR5-6400 Ch{ch} {corner} Write Eye Diagram (IBIS-AMI + DFE Active)"
        return f"DDR4-3200 Ch{ch} {corner} Write Eye Diagram (IBIS-AMI + DFE Off)"
    return f"IBIS-AMI 2D Data Eye Diagram ({os.path.basename(csv_path)})"

def compute_eye_metrics(vrefs, grid, threshold=0.02):
    """Compute max passing width, center height, and peak margin coordinates."""
    passing = grid > threshold
    best_w = 0
    best_vref_idx = len(vrefs) // 2

    for r in range(grid.shape[0]):
        run = 0
        max_run = 0
        for c in range(grid.shape[1]):
            if passing[r, c]:
                run += 1
                if run > max_run:
                    max_run = run
            else:
                run = 0
        if max_run > best_w:
            best_w = max_run
            best_vref_idx = r

    center_tap = grid.shape[1] // 2
    best_h = int(np.sum(passing[:, center_tap]))

    peak_idx = np.unravel_index(np.argmax(grid), grid.shape)
    peak_vref = int(vrefs[peak_idx[0]])
    peak_tap = int(peak_idx[1])
    peak_margin = float(grid[peak_idx])

    return {
        "width_taps": best_w,
        "height_steps": best_h,
        "best_vref": int(vrefs[best_vref_idx]),
        "peak_vref": peak_vref,
        "peak_tap": peak_tap,
        "peak_margin": peak_margin,
    }

def plot_eye(csv_path, png_path, title=None, threshold=0.02):
    vrefs, grid = load_eye_csv(csv_path)
    metrics = compute_eye_metrics(vrefs, grid, threshold=threshold)

    taps = np.arange(grid.shape[1])
    fig, ax = plt.subplots(figsize=(10, 6), dpi=150)

    clipped = np.clip(grid, -0.25, 1.0)
    im = ax.imshow(
        clipped,
        origin="lower",
        aspect="auto",
        extent=[0, 63, int(vrefs[0]), int(vrefs[-1])],
        cmap="inferno",
        vmin=-0.25,
        vmax=1.0,
    )

    tap_grid, vref_grid = np.meshgrid(taps, vrefs)
    cs_pass = ax.contour(
        tap_grid, vref_grid, grid,
        levels=[threshold], colors=["#00FFAA"], linewidths=2.0
    )
    ax.clabel(cs_pass, fmt={threshold: f"Pass ({threshold:.2f})"}, fontsize=8)

    ax.contour(
        tap_grid, vref_grid, grid,
        levels=[0.20, 0.45, 0.70],
        colors=["white"], linewidths=0.8, linestyles="--", alpha=0.75
    )

    ax.axvline(32, color="cyan", linestyle=":", linewidth=1.1, alpha=0.8, label="Nominal Center (Tap 32)")
    ax.plot(
        metrics["peak_tap"], metrics["peak_vref"],
        marker="+", markersize=12, markeredgewidth=2.0, color="#00FFAA",
        label=f"Peak Margin ({metrics['peak_margin']:.2f} @ Tap {metrics['peak_tap']}, Vref {metrics['peak_vref']})"
    )

    cbar = fig.colorbar(im, ax=ax, pad=0.02)
    cbar.set_label("Normalized Voltage Margin (V / V_swing)", fontsize=10)

    plot_title = title or format_title_from_csv(csv_path)
    ax.set_title(plot_title, fontsize=12, fontweight="bold", pad=10)
    ax.set_xlabel("PI Delay Tap (0..63 = 1.0 UI)", fontsize=10)
    ax.set_ylabel("Receiver Vref DAC Code (0..127)", fontsize=10)
    ax.set_xlim(0, 63)
    ax.set_ylim(int(vrefs[0]), int(vrefs[-1]))
    ax.grid(True, linestyle=":", alpha=0.25, color="white")
    ax.legend(loc="upper right", fontsize=8, framealpha=0.85)

    summary = (
        f"Eye Width: {metrics['width_taps']}/64 taps ({metrics['width_taps'] / 64.0:.2f} UI)  |  "
        f"Eye Height: {metrics['height_steps']}/128 steps  |  "
        f"Optimal Vref: {metrics['best_vref']}"
    )
    fig.text(0.5, 0.01, summary, ha="center", fontsize=9, fontweight="bold")

    os.makedirs(os.path.dirname(os.path.abspath(png_path)), exist_ok=True)
    plt.tight_layout(rect=[0, 0.03, 1, 1])
    plt.savefig(png_path)
    plt.close(fig)
    print(f"[✓ Plot] Saved 2D eye diagram to {png_path} ({summary})")


def main():
    parser = argparse.ArgumentParser(description="Plot 2D eye diagram PNG from IBIS-AMI CSV heatmap.")
    parser.add_argument(
        "-i", "--input",
        required=True,
        help="Input 128x64 eye margin CSV path (e.g., logs/lpddr5_ch2_ss_eye_heatmap.csv)"
    )
    parser.add_argument(
        "-o", "--output",
        default=None,
        help="Output PNG image path (default: <input_stem>.png)"
    )
    parser.add_argument(
        "-t", "--title",
        default=None,
        help="Custom chart title (default: auto-derived from CSV filename)"
    )
    args = parser.parse_args()

    if not os.path.exists(args.input):
        sys.stderr.write(f"[Error] Eye CSV not found: {args.input}\n")
        sys.exit(1)

    output_path = args.output or (os.path.splitext(args.input)[0] + ".png")
    plot_eye(args.input, output_path, title=args.title)

if __name__ == "__main__":
    main()
