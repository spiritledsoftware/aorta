#!/usr/bin/env python3
"""Head-to-head benchmark harness: Aorta vs JSCore (high-res wall ms, peak memory footprint MB, retired CPU instructions)."""

import argparse
import glob
import os
import re
import statistics
import subprocess
import time

JSC_BIN = "/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc"
AORTA_BIN = os.path.expanduser("~/src/aorta/target/aorta")
BENCH_DIR = os.path.expanduser("~/src/aorta/bench")


def measure_one(cmd: list[str], runs: int = 3) -> dict:
    reals, cpus, rsss, footprints, instrs = [], [], [], [], []
    last_out = None
    for _ in range(runs):
        t0 = time.perf_counter()
        proc = subprocess.run(
            ["/usr/bin/time", "-l", *cmd],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=60,
        )
        dt_ms = (time.perf_counter() - t0) * 1000.0
        if proc.returncode != 0:
            return {"error": f"rc={proc.returncode}: {proc.stderr[:200]}"}
        last_out = proc.stdout.strip()
        err = proc.stderr
        m_time = re.search(r"([\d.]+)\s+real\s+([\d.]+)\s+user\s+([\d.]+)\s+sys", err)
        m_rss = re.search(r"(\d+)\s+maximum resident set size", err)
        m_foot = re.search(r"(\d+)\s+peak memory footprint", err)
        m_ins = re.search(r"(\d+)\s+instructions retired", err)
        reals.append(dt_ms)
        if m_time:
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
    ap.add_argument("--aorta", default=AORTA_BIN)
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--filter", default=None)
    args = ap.parse_args()

    benches = sorted(glob.glob(os.path.join(BENCH_DIR, "*.js")))
    if args.filter:
        benches = [b for b in benches if args.filter in os.path.basename(b)]

    print(f"{'Benchmark':18s} | {'Aorta ms':>8s} {'JSC ms':>8s} {'Speedup':>7s} | {'Aorta MB':>8s} {'JSC MB':>7s} {'MemRatio':>8s} | {'Aorta GIns':>10s} {'JSC GIns':>8s} {'CPURatio':>8s}")
    print("-" * 114)
    spds, mems, cpus = [], [], []
    for b in benches:
        name = os.path.basename(b)[:-3]
        jsc = measure_one([JSC_BIN, b], args.runs)
        ao = measure_one([args.aorta, b], args.runs)
        if "error" in ao:
            print(f"{name:18s} | ERROR: {ao['error']}")
            continue
        if ao["out"] != jsc["out"]:
            print(f"{name:18s} | OUTPUT MISMATCH: aorta={ao['out']!r} vs jsc={jsc['out']!r}")
            continue
        spd = jsc["real_ms"] / max(ao["real_ms"], 0.05)
        mem = jsc["foot_mb"] / max(ao["foot_mb"], 0.01)
        cpu = jsc["instrs"] / max(ao["instrs"], 1)
        spds.append(spd)
        mems.append(mem)
        cpus.append(cpu)
        print(
            f"{name:18s} | {ao['real_ms']:8.2f} {jsc['real_ms']:8.2f} {spd:6.2f}x | "
            f"{ao['foot_mb']:8.2f} {jsc['foot_mb']:7.2f} {mem:7.2f}x | "
            f"{ao['instrs']/1e9:10.3f} {jsc['instrs']/1e9:8.3f} {cpu:7.2f}x"
        )
    if spds:
        import math
        g_spd = math.exp(sum(math.log(x) for x in spds) / len(spds))
        g_mem = math.exp(sum(math.log(x) for x in mems) / len(mems))
        g_cpu = math.exp(sum(math.log(x) for x in cpus) / len(cpus))
        print("-" * 114)
        print(f"{'GEOMEAN':18s} | {'':>8s} {'':>8s} {g_spd:6.2f}x | {'':>8s} {'':>7s} {g_mem:7.2f}x | {'':>10s} {'':>8s} {g_cpu:7.2f}x")


if __name__ == "__main__":
    main()
