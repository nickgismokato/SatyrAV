#!/usr/bin/env python3
"""Summary of a SatyrAV performance log (<project>/perflog/*-perf.csv).

    python3 tools/perflog-summary.py MatRevy2026-2026-12-24-1-perf.csv
    python3 tools/perflog-summary.py run.csv --plot frames.png   # needs matplotlib

Prints how long the show ran, the frame rate, the worst seconds, where the
frame time went (average per stage, biggest first), text and video numbers,
and memory peaks. Only the standard library is needed, unless --plot.
"""
import argparse
import csv
import sys


def num(row, key):
    try:
        return float(row.get(key, "") or "nan")
    except ValueError:
        return float("nan")


def ok(v):
    return v == v  # not NaN


def mean(values):
    values = [v for v in values if ok(v)]
    return sum(values) / len(values) if values else float("nan")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("csv", help="a *-perf.csv file")
    ap.add_argument("--worst", type=int, default=10, help="how many worst seconds to list (10)")
    ap.add_argument("--plot", metavar="PNG", help="also draw frame times per second to this file")
    args = ap.parse_args()

    with open(args.csv, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    if not rows:
        sys.exit("No rows: the show ran for less than a second.")

    stages = [k[:-7] for k in rows[0] if k.endswith("_avg_ms") and k != "frame_avg_ms"]
    seconds = len(rows)
    fps = [num(r, "fps") for r in rows]

    print(f"File:      {args.csv}")
    print(f"Length:    {seconds} s ({seconds // 60} min {seconds % 60} s)")
    print(f"FPS:       average {mean(fps):.1f}, lowest {min(v for v in fps if ok(v)):.1f}")
    print(f"Frames:    over 16.7 ms {sum(int(num(r, 'frames_over_16_7ms')) for r in rows)}, "
          f"over 33.3 ms {sum(int(num(r, 'frames_over_33_3ms')) for r in rows)}, "
          f"spikes {sum(int(num(r, 'spikes')) for r in rows)} (each is in the .log)")
    print()

    print(f"Worst {args.worst} seconds (by longest frame):")
    worst = sorted(rows, key=lambda r: -num(r, "frame_max_ms"))[: args.worst]
    for r in worst:
        top = max(stages, key=lambda s: num(r, s + "_max_ms"))
        video = r.get("video") or "-"
        print(f"  {num(r, 'time_s'):8.1f} s  max {num(r, 'frame_max_ms'):7.1f} ms  "
              f"fps {num(r, 'fps'):5.1f}  biggest stage {top} {num(r, top + '_max_ms'):.1f} ms  video {video}")
    print()

    print("Where a frame's time goes (average ms per frame, whole show):")
    total = mean([num(r, "frame_avg_ms") for r in rows])
    parts = sorted(((mean([num(r, s + "_avg_ms") for r in rows]), s) for s in stages), reverse=True)
    measured = 0.0
    for v, s in parts:
        if ok(v) and v >= 0.005:
            measured += v
            print(f"  {s:20} {v:7.3f}  ({100 * v / total:4.1f} %)")
    print(f"  {'not measured':20} {max(0.0, total - measured):7.3f}  "
          f"(outside the timed stages)")
    print(f"  {'whole frame':20} {total:7.3f}")
    print()

    def per_second(key):
        return mean([num(r, key) for r in rows])

    print("Text, per second:")
    print(f"  drawn {per_second('text_draws'):.0f}, rasterised {per_second('text_rasterised'):.0f} "
          f"(slave {per_second('slave_text_rasterised'):.0f}), "
          f"uploaded {per_second('text_bytes_uploaded') / 1e6:.1f} MB")
    decoded = [r for r in rows if r.get("video")]
    if decoded:
        print("Video:")
        modes = sorted({r.get("decode_mode", "") for r in decoded} - {""})
        print(f"  {len(decoded)} s with a clip; decode modes {', '.join(modes) or '-'}")
        print(f"  frames skipped {sum(int(num(r, 'video_frames_skipped')) for r in rows)}, "
              f"watchdog events {sum(int(num(r, 'watchdog_events')) for r in rows)}")
        print(f"  per frame: decode {mean([num(r, 'decode_ms_per_frame') for r in decoded]):.2f} ms, "
              f"transfer {mean([num(r, 'transfer_ms_per_frame') for r in decoded]):.2f} ms, "
              f"scale {mean([num(r, 'scale_ms_per_frame') for r in decoded]):.2f} ms")
    print("Memory (peak):")
    for key, label in (("ram_mb", "RAM"), ("vram_used_mb", "VRAM"), ("preload_mb", "video preload"),
                       ("image_cache_mb", "picture cache"), ("texture_estimate_mb", "texture estimate")):
        values = [num(r, key) for r in rows if ok(num(r, key))]
        print(f"  {label:17} {max(values):.0f} MB" if values else f"  {label:17} -")
    cpu = [num(r, "cpu_pct") for r in rows if ok(num(r, "cpu_pct"))]
    if cpu:
        print(f"CPU: average {mean(cpu):.0f} %, peak {max(cpu):.0f} % of the whole machine")

    if args.plot:
        try:
            import matplotlib
            matplotlib.use("Agg")
            import matplotlib.pyplot as plt
        except ImportError:
            sys.exit("--plot needs matplotlib (pip install matplotlib)")
        t = [num(r, "time_s") for r in rows]
        fig, ax = plt.subplots(figsize=(12, 4))
        ax.plot(t, [num(r, "frame_max_ms") for r in rows], label="longest frame", linewidth=1)
        ax.plot(t, [num(r, "frame_p95_ms") for r in rows], label="95th percentile", linewidth=1)
        ax.plot(t, [num(r, "frame_avg_ms") for r in rows], label="average", linewidth=1)
        ax.axhline(33.3, color="grey", linestyle=":", linewidth=1)
        ax.set_xlabel("show time (s)")
        ax.set_ylabel("frame time (ms)")
        ax.legend(loc="upper right")
        fig.tight_layout()
        fig.savefig(args.plot, dpi=120)
        print(f"Plot: {args.plot}")


if __name__ == "__main__":
    main()
