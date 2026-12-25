#!/usr/bin/env python3
"""Head-to-head benchmark harness: BloodJS vs JSCore vs Node/V8 (speed, CPU, peak RSS/footprint)."""

import argparse
import glob
import os
import re
import statistics
import subprocess
import sys

JSC_BIN = "/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc"
BLOODJS_BIN = os.path.expanduser("~/src/bloodjs/target/bloodjs")
BENCH_DIR = os.path.expanduser("~/src/bloodjs/bench")


def measure_one(cmd: list[str], runs: int = 3) -> dict | None:
    reals, cpus, rsss, footprints, instrs = [], [], [], [], []
    last_out = None
    for _ in range(runs):
        proc = subprocess.run(
            ["/usr/bin/time", "-l", *cmd],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=60,
        )
        if proc.returncode != 0:
            return {"error": f"rc={proc.returncode}: {proc.stderr[:200]}"}
        last_out = proc.stdout.strip()
        err = proc.stderr
        m_time = re.search(r"([\d.]+)\s+real\s+([\d.]+)\s+user\s+([\d.]+)\s+sys", err)
        m_rss = re.search(r"(\d+)\s+maximum resident set size", err)
        m_foot = re.search(r"(\d+)\s+peak memory footprint", err)
        m_ins = re.search(r"(\d+)\s+instructions retired", err)
        if m_time:
            reals.append(float(m_time.group(1)) * 1000.0)
            cpus.append((float(m_time.group(2)) + float(m_time.group(3))) * 1000.0)
        if m_rss:
            rsss.append(int(m_rss.group(1)) / (1024 * 1024))
        if m_foot:
            footprints.append(int(m_foot.group(1)) / (1024 * 1024))
        if m_ins:
            instrs.append(int(m_ins.group(1)))
    return {
        "real_ms": statistics.median(reals) if reals else 0.0,
        "cpu_ms": statistics.median(cpus) if cpus else 0.0,
        "rss_mb": statistics.median(rsss) if rsss else 0.0,
        "foot_mb": statistics.median(footprints) if footprints else 0.0,
        "instrs": int(statistics.median(instrs)) if instrs else 0,
        "out": last_out,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bloodjs", default=BLOODJS_BIN)
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--filter", default=None)
    args = ap.parse_args()

    benches = sorted(glob.glob(os.path.join(BENCH_DIR, "*.js")))
    if args.filter:
        benches = [b for b in benches if args.filter in os.path.basename(b)]

    print(f"{'Benchmark':20s} | {'BJS ms':>7s} {'JSC ms':>7s} {'Speedup':>7s} | {'BJS MB':>6s} {'JSC MB':>6s} {'MemRatio':>8s} | {'BJS GIns':>8s} {'JSC GIns':>8s} {'CPURatio':>8s}")
    print("-" * 108)
    for b in benches:
        name = os.path.basename(b)[:-3]
        jsc = measure_one([JSC_BIN, b], args.runs)
        bjs = measure_one([args.bloodjs, b], args.runs)
        if "error" in bjs:
            print(f"{name:20s} | ERROR: {bjs['error']}")
            continue
        if bjs["out"] != jsc["out"]:
            print(f"{name:20s} | OUTPUT MISMATCH: bjs={bjs['out']!r} vs jsc={jsc['out']!r}")
            continue
        spd = jsc["real_ms"] / max(bjs["real_ms"], 0.1)
        mem = jsc["foot_mb"] / max(bjs["foot_mb"], 0.01)
        cpu = jsc["instrs"] / max(bjs["instrs"], 1)
        print(
            f"{name:20s} | {bjs['real_ms']:7.1f} {jsc['real_ms']:7.1f} {spd:6.2f}x | "
            f"{bjs['foot_mb']:6.2f} {jsc['foot_mb']:6.2f} {mem:7.2f}x | "
            f"{bjs['instrs']/1e9:8.3f} {jsc['instrs']/1e9:8.3f} {cpu:7.2f}x"
        )


if __name__ == "__main__":
    main()
