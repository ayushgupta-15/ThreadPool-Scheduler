#!/usr/bin/env python3
"""
plot_benchmark.py — Visualize ThreadPool Scheduler benchmark results.

Usage:
    python3 scripts/plot_benchmark.py output/benchmark_results.csv
    python3 scripts/plot_benchmark.py output/benchmark_results.csv --save
"""

import sys
import csv
import argparse
from pathlib import Path

# ── Try importing matplotlib, give friendly message if absent ──
try:
    import matplotlib
    matplotlib.use("Agg")          # non-interactive backend
    import matplotlib.pyplot as plt
    import matplotlib.gridspec as gridspec
    HAS_MPL = True
except ImportError:
    HAS_MPL = False

# ── ANSI colors for terminal table ───────────────────────────
RESET  = "\033[0m";  BOLD = "\033[1m"
GREEN  = "\033[92m"; YELLOW = "\033[93m"; CYAN = "\033[96m"; GRAY = "\033[90m"


def load_csv(path: str) -> list[dict]:
    rows = []
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            rows.append({
                "threads":      int(row["threads"]),
                "tasks":        int(row["tasks"]),
                "runtime_ms":   float(row["runtime_ms"]),
                "throughput":   float(row["throughput_tasks_per_sec"]),
                "latency_us":   float(row["avg_latency_us"]),
                "speedup":      float(row["speedup"]),
                "efficiency":   float(row["efficiency_pct"]),
                "utilization":  float(row["utilization_pct"]),
                "task_type":    row["task_type"],
                "policy":       row["policy"],
            })
    return rows


def print_table(rows: list[dict]) -> None:
    """Pretty-print results to terminal."""
    print(f"\n{BOLD}{CYAN}{'─'*64}{RESET}")
    print(f"  {BOLD}{'Threads':>7}  {'Runtime':>9}  {'Throughput':>14}  "
          f"{'Speedup':>8}  {'Eff%':>6}  {'Util%':>6}{RESET}")
    print(f"{GRAY}{'─'*64}{RESET}")

    for r in rows:
        eff_color = GREEN if r["efficiency"] >= 70 else YELLOW
        thr_str = (f"{r['throughput']/1e6:.2f}M t/s"
                   if r["throughput"] >= 1e6
                   else f"{r['throughput']/1e3:.1f}K t/s")
        print(
            f"  {CYAN}{r['threads']:>7}{RESET}"
            f"  {r['runtime_ms']:>8.2f}ms"
            f"  {thr_str:>14}"
            f"  {YELLOW}{r['speedup']:>7.2f}x{RESET}"
            f"  {eff_color}{r['efficiency']:>5.1f}%{RESET}"
            f"  {r['utilization']:>5.1f}%"
        )
    print(f"{GRAY}{'─'*64}{RESET}\n")

    # Amdahl insight
    best = max(rows, key=lambda r: r["throughput"])
    print(f"  {BOLD}Best config:{RESET}  {CYAN}{best['threads']} threads{RESET} "
          f"→ {YELLOW}{best['throughput']/1e3:.1f}K tasks/s{RESET}, "
          f"speedup {GREEN}{best['speedup']:.2f}x{RESET}\n")


def plot(rows: list[dict], save: bool, out_dir: str) -> None:
    """Generate 4-panel benchmark chart."""
    if not HAS_MPL:
        print("  matplotlib not found. Install with: pip3 install matplotlib")
        print("  Skipping chart generation.")
        return

    threads    = [r["threads"]    for r in rows]
    runtime    = [r["runtime_ms"] for r in rows]
    throughput = [r["throughput"] / 1000 for r in rows]   # K tasks/s
    speedup    = [r["speedup"]    for r in rows]
    efficiency = [r["efficiency"] for r in rows]
    util       = [r["utilization"]for r in rows]

    # Ideal speedup reference line
    ideal_speedup = [float(t) for t in threads]

    # ── Styling ──────────────────────────────────────────────
    plt.rcParams.update({
        "figure.facecolor": "#0d1117",
        "axes.facecolor":   "#161b22",
        "axes.edgecolor":   "#30363d",
        "axes.labelcolor":  "#c9d1d9",
        "axes.titlecolor":  "#e6edf3",
        "axes.grid":        True,
        "grid.color":       "#21262d",
        "grid.linewidth":   0.8,
        "xtick.color":      "#8b949e",
        "ytick.color":      "#8b949e",
        "text.color":       "#c9d1d9",
        "font.family":      "monospace",
        "legend.facecolor": "#21262d",
        "legend.edgecolor": "#30363d",
    })

    fig = plt.figure(figsize=(14, 9))
    fig.suptitle(
        f"ThreadPool Scheduler — Benchmark Results\n"
        f"Tasks: {rows[0]['tasks']:,}  |  Type: {rows[0]['task_type']}  "
        f"|  Policy: {rows[0]['policy']}",
        fontsize=13, fontweight="bold", color="#e6edf3", y=0.98
    )

    gs = gridspec.GridSpec(2, 2, figure=fig, hspace=0.45, wspace=0.35)

    ACCENT   = "#58a6ff"   # blue
    SUCCESS  = "#3fb950"   # green
    WARNING  = "#d29922"   # amber
    DANGER   = "#f85149"   # red

    # ── Panel 1: Runtime ─────────────────────────────────────
    ax1 = fig.add_subplot(gs[0, 0])
    ax1.plot(threads, runtime, "o-", color=ACCENT, linewidth=2,
             markersize=7, markerfacecolor=ACCENT)
    ax1.fill_between(threads, runtime, alpha=0.15, color=ACCENT)
    ax1.set_title("Runtime (ms)", fontweight="bold")
    ax1.set_xlabel("Threads"); ax1.set_ylabel("ms")
    ax1.set_xticks(threads)

    # ── Panel 2: Throughput ──────────────────────────────────
    ax2 = fig.add_subplot(gs[0, 1])
    ax2.plot(threads, throughput, "o-", color=SUCCESS, linewidth=2,
             markersize=7, markerfacecolor=SUCCESS)
    ax2.fill_between(threads, throughput, alpha=0.15, color=SUCCESS)
    ax2.set_title("Throughput (K tasks/s)", fontweight="bold")
    ax2.set_xlabel("Threads"); ax2.set_ylabel("K tasks/s")
    ax2.set_xticks(threads)

    # ── Panel 3: Speedup vs ideal ────────────────────────────
    ax3 = fig.add_subplot(gs[1, 0])
    ax3.plot(threads, ideal_speedup, "--", color="#8b949e",
             linewidth=1.5, label="Ideal (linear)")
    ax3.plot(threads, speedup, "o-", color=WARNING, linewidth=2,
             markersize=7, markerfacecolor=WARNING, label="Actual")
    ax3.fill_between(threads, speedup, alpha=0.15, color=WARNING)
    ax3.set_title("Speedup vs Ideal", fontweight="bold")
    ax3.set_xlabel("Threads"); ax3.set_ylabel("Speedup (×)")
    ax3.set_xticks(threads)
    ax3.legend(fontsize=9)

    # ── Panel 4: Efficiency & Utilization ────────────────────
    ax4 = fig.add_subplot(gs[1, 1])
    ax4.plot(threads, efficiency, "o-", color=SUCCESS, linewidth=2,
             markersize=7, markerfacecolor=SUCCESS, label="Scaling efficiency %")
    ax4.plot(threads, util, "s--", color=DANGER, linewidth=1.5,
             markersize=6, markerfacecolor=DANGER, label="Thread utilization %")
    ax4.axhline(100, color="#8b949e", linestyle=":", linewidth=1)
    ax4.set_title("Efficiency & Utilization (%)", fontweight="bold")
    ax4.set_xlabel("Threads"); ax4.set_ylabel("%")
    ax4.set_xticks(threads)
    ax4.set_ylim(0, 115)
    ax4.legend(fontsize=9)

    if save:
        out = Path(out_dir) / "benchmark_chart.png"
        out.parent.mkdir(parents=True, exist_ok=True)
        plt.savefig(out, dpi=150, bbox_inches="tight")
        print(f"  Chart saved → {out}")
    else:
        plt.savefig("/tmp/benchmark_chart.png", dpi=150, bbox_inches="tight")
        print("  Chart saved → /tmp/benchmark_chart.png")

    plt.close()


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Visualize ThreadPool Scheduler benchmark CSV results."
    )
    parser.add_argument("csv_path", help="Path to benchmark_results.csv")
    parser.add_argument("--save", action="store_true",
                        help="Save chart to output/ directory")
    parser.add_argument("--out-dir", default="output",
                        help="Output directory for saved chart (default: output/)")
    args = parser.parse_args()

    rows = load_csv(args.csv_path)
    if not rows:
        print("No data found in CSV."); sys.exit(1)

    print_table(rows)
    plot(rows, args.save, args.out_dir)


if __name__ == "__main__":
    main()
