#!/usr/bin/env python3
"""Head-to-head benchmark harness for Aorta vs JSCore (and optional Bun).

Runs the micro suite (bench/*.js) and/or the JetStream2-class suite
(bench/jetstream/*.js), verifying deterministic stdout parity across engines.
Outputs a Markdown table with medians, geomean speedups, and optional peak RSS.
"""

import argparse
import glob
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import time

JSC_BIN = "/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc"
REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH_DIR = os.path.join(REPO_ROOT, "bench")
JETSTREAM_DIR = os.path.join(BENCH_DIR, "jetstream")
_LOCAL_AORTA = os.path.join(REPO_ROOT, "target", "aorta")
AORTA_BIN = _LOCAL_AORTA if os.path.exists(_LOCAL_AORTA) else os.path.expanduser("~/src/aorta/target/aorta")

IS_MACOS = platform.system() == "Darwin"
TIME_CMD = ["/usr/bin/time", "-l"] if IS_MACOS else ["/usr/bin/time", "-v"]

# Bun does not define the `print` global that jsc/aorta expose; shim it for the
# legacy micro scripts that call `print(...)` directly.
BUN_PRELUDE = "globalThis.print = globalThis.print || console.log; require(process.argv[1]);"


def suite_files(suite: str) -> dict[str, list[str]]:
    out: dict[str, list[str]] = {}
    if suite in ("micro", "all"):
        out["micro"] = sorted(glob.glob(os.path.join(BENCH_DIR, "*.js")))
    if suite in ("jetstream", "all"):
        out["jetstream"] = sorted(glob.glob(os.path.join(JETSTREAM_DIR, "*.js")))
    return out


def runtime_cmd(kind: str, binary: str, path: str, suite: str) -> list[str]:
    if kind == "bun":
        return [binary, "-e", BUN_PRELUDE, os.path.abspath(path)]
    return [binary, path]


def parse_time_ms(err: str) -> float:
    # BSD /usr/bin/time -l: "0.08 real 0.07 user 0.01 sys"
    m = re.search(r"([\d.]+)\s+real\s+([\d.]+)\s+user\s+([\d.]+)\s+sys", err)
    if m:
        return float(m.group(1)) * 1000.0
    return 0.0


def parse_peak_mb(err: str) -> float:
    m = re.search(r"(\d+)\s+peak memory footprint", err)
    if m:
        return int(m.group(1)) / (1024.0 * 1024.0)
    m = re.search(r"(\d+)\s+maximum resident set size", err)
    if m:
        return int(m.group(1)) / (1024.0 * 1024.0)
    m = re.search(r"Maximum resident set size \(kbytes\):\s*(\d+)", err)
    if m:
        return int(m.group(1)) / 1024.0
    return 0.0


def parse_instrs(err: str) -> int:
    m = re.search(r"(\d+)\s+instructions retired", err)
    return int(m.group(1)) if m else 0


def measure_one(cmd: list[str], runs: int = 3, timeout: int = 120) -> dict:
    reals, rsss, instrs = [], [], []
    last_out = None
    for _ in range(max(1, runs)):
        t0 = time.perf_counter()
        try:
            proc = subprocess.run(
                [*TIME_CMD, *cmd],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=timeout,
            )
        except subprocess.TimeoutExpired:
            return {"error": f"timeout>{timeout}s"}
        dt_ms = (time.perf_counter() - t0) * 1000.0
        if proc.returncode != 0:
            detail = (proc.stderr or proc.stdout or "").strip().splitlines()
            msg = " | ".join(detail[:3])
            return {"error": f"rc={proc.returncode}: {msg[:200]}"}
        last_out = proc.stdout.strip()
        err = proc.stderr
        reals.append(dt_ms)
        rss = parse_peak_mb(err)
        if rss > 0:
            rsss.append(rss)
        ins = parse_instrs(err)
        if ins > 0:
            instrs.append(ins)
    return {
        "real_ms": statistics.median(reals) if reals else 0.0,
        "rss_mb": statistics.median(rsss) if rsss else 0.0,
        "instrs": int(statistics.median(instrs)) if instrs else 0,
        "out": last_out,
    }


def geomean(vals: list[float]) -> float:
    return math.exp(sum(math.log(v) for v in vals) / len(vals))


def fmt_ratio(v: float | None) -> str:
    return f"{v:.2f}x" if v is not None else "—"


def main() -> int:
    ap = argparse.ArgumentParser(description="Aorta vs JSCore (and optional Bun) benchmark harness")
    ap.add_argument("--aorta", default=AORTA_BIN, help=f"Path to aorta binary (default: {AORTA_BIN})")
    ap.add_argument("--runs", type=int, default=3, help="Runs per benchmark (median reported, default 3)")
    ap.add_argument("--filter", default=None, help="Only run benchmarks whose filename contains this substring")
    ap.add_argument("--suite", choices=["micro", "jetstream", "all"], default="all",
                    help="Benchmark suite to run: micro, jetstream, or all (default: all)")
    ap.add_argument("--bun", action="store_true", help="Also benchmark Bun (in addition to Aorta and JSC)")
    ap.add_argument("--rss", action="store_true", help="Include peak RSS memory columns")
    ap.add_argument("--timeout", type=int, default=120, help="Per-run timeout in seconds (default 120)")
    args = ap.parse_args()

    if not os.path.isfile(JSC_BIN):
        print(f"ERROR: jsc binary not found at {JSC_BIN}", file=sys.stderr)
        return 1
    if not (os.path.isfile(args.aorta) and os.access(args.aorta, os.X_OK)):
        print(f"ERROR: aorta binary not found at {args.aorta} (build it or pass --aorta)", file=sys.stderr)
        return 1
    bun_bin = None
    if args.bun:
        found = shutil.which("bun")
        if not found:
            print("ERROR: --bun requested but bun was not found on PATH", file=sys.stderr)
            return 1
        bun_bin = os.path.realpath(found)

    suites = suite_files(args.suite)
    for suite_name, files in suites.items():
        if args.filter:
            files = [f for f in files if args.filter in os.path.basename(f)[:-3]]
            suites[suite_name] = files
    suites = {k: v for k, v in suites.items() if v}
    if not suites:
        print("ERROR: no benchmarks matched the selected suite/filter", file=sys.stderr)
        return 1

    headers = ["Benchmark", "Aorta ms", "JSC ms", "Speedup"]
    if bun_bin:
        headers += ["Bun ms", "Aorta/Bun"]
    if args.rss:
        headers += ["Aorta MB", "JSC MB", "MemRatio"]
        if bun_bin:
            headers.append("Bun MB")

    print("| " + " | ".join(headers) + " |")
    print("| " + " | ".join(["---"] + ["---:"] * (len(headers) - 1)) + " |")

    failures: list[str] = []
    all_speedups: list[float] = []
    all_bun_ratios: list[float] = []
    all_mems: list[float] = []

    for suite_name, files in suites.items():
        suite_speedups: list[float] = []
        suite_bun: list[float] = []
        suite_mems: list[float] = []
        for path in files:
            name = os.path.basename(path)[:-3]
            jsc_cmd = runtime_cmd("jsc", JSC_BIN, path, suite_name)
            ao_cmd = runtime_cmd("aorta", args.aorta, path, suite_name)
            jsc = measure_one(jsc_cmd, args.runs, args.timeout)
            ao = measure_one(ao_cmd, args.runs, args.timeout)
            if "error" in jsc:
                failures.append(f"{name} [jsc]: {jsc['error']}")
                continue
            if "error" in ao:
                failures.append(f"{name} [aorta]: {ao['error']}")
                continue
            if ao["out"] != jsc["out"]:
                failures.append(f"{name}: stdout mismatch aorta={ao['out']!r} vs jsc={jsc['out']!r}")
                continue
            bun = None
            if bun_bin:
                bun_cmd = runtime_cmd("bun", bun_bin, path, suite_name)
                bun = measure_one(bun_cmd, args.runs, args.timeout)
                if "error" in bun:
                    failures.append(f"{name} [bun]: {bun['error']}")
                    bun = None
                elif bun["out"] != jsc["out"]:
                    failures.append(f"{name}: stdout mismatch bun={bun['out']!r} vs jsc={jsc['out']!r}")
                    bun = None

            spd = jsc["real_ms"] / max(ao["real_ms"], 0.05)
            mem = jsc["rss_mb"] / max(ao["rss_mb"], 0.01) if ao["rss_mb"] > 0 and jsc["rss_mb"] > 0 else None
            cells = [name, f"{ao['real_ms']:.2f}", f"{jsc['real_ms']:.2f}", f"{spd:.2f}x"]
            suite_speedups.append(spd)
            all_speedups.append(spd)
            if bun_bin:
                if bun:
                    bun_ratio = bun["real_ms"] / max(ao["real_ms"], 0.05)
                    cells += [f"{bun['real_ms']:.2f}", f"{bun_ratio:.2f}x"]
                    suite_bun.append(bun_ratio)
                    all_bun_ratios.append(bun_ratio)
                else:
                    cells += ["ERR", "—"]
            if args.rss:
                cells += [
                    f"{ao['rss_mb']:.2f}" if ao["rss_mb"] > 0 else "—",
                    f"{jsc['rss_mb']:.2f}" if jsc["rss_mb"] > 0 else "—",
                    fmt_ratio(mem),
                ]
                if mem is not None:
                    suite_mems.append(mem)
                    all_mems.append(mem)
                if bun_bin:
                    cells.append(f"{bun['rss_mb']:.2f}" if bun and bun["rss_mb"] > 0 else "—")
            print("| " + " | ".join(cells) + " |")

        if suite_speedups:
            gcell = [f"**GEOMEAN ({suite_name})**", "", "", f"**{geomean(suite_speedups):.2f}x**"]
            if bun_bin:
                if suite_bun:
                    gcell += ["", f"**{geomean(suite_bun):.2f}x**"]
                else:
                    gcell += ["", "—"]
            if args.rss:
                if suite_mems:
                    gcell += ["", "", f"**{geomean(suite_mems):.2f}x**"]
                else:
                    gcell += ["", "", "—"]
                if bun_bin:
                    gcell.append("")
            print("| " + " | ".join(gcell) + " |")

    if len(suites) > 1 and all_speedups:
        gcell = ["**GEOMEAN (all)**", "", "", f"**{geomean(all_speedups):.2f}x**"]
        if bun_bin:
            gcell += ["", f"**{geomean(all_bun_ratios):.2f}x**" if all_bun_ratios else "—"]
        if args.rss:
            gcell += ["", "", f"**{geomean(all_mems):.2f}x**" if all_mems else "—"]
            if bun_bin:
                gcell.append("")
        print("| " + " | ".join(gcell) + " |")

    if failures:
        print("\n### Failures", file=sys.stderr)
        for f in failures:
            print(f"- {f}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
