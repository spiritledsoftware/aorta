#!/usr/bin/env python3
"""Parallel Node.js official test suite compliance runner for Aorta."""

import argparse
import concurrent.futures
import glob
import json
import os
import re
import subprocess
import time
from collections import Counter, defaultdict

NODE_TESTS_ROOT = os.environ.get("NODE_TESTS_DIR") or (
    "/opt/node-tests" if os.path.isdir("/opt/node-tests/test/parallel") else os.path.expanduser("~/src/node-tests")
)


def discover_tests(suite: str, pattern: str | None) -> list[str]:
    if suite == "parallel":
        files = sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", "test-*.js")))
        files += sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", "test-*.mjs")))
    elif suite == "esm":
        files = sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/es-module", "test-*.js")))
        files += sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/es-module", "test-*.mjs")))
    else:
        files = sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", f"test-{suite}*.js")))
        files += sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", f"test-{suite}*.mjs")))

    selected = []
    for f in files:
        base = os.path.basename(f)
        if pattern and pattern not in base:
            continue
        selected.append(f)
    return selected


def run_one(binary: str, test_file: str, timeout: float) -> dict:
    rel = os.path.relpath(test_file, NODE_TESTS_ROOT)
    cmd = [binary, test_file]
    t0 = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
            text=True,
            errors="replace",
            cwd=NODE_TESTS_ROOT,
        )
        dt = time.monotonic() - t0
        ok = proc.returncode == 0
        err_line = ""
        if not ok:
            combined = (proc.stderr or "") + "\n" + (proc.stdout or "")
            for line in combined.splitlines():
                line = line.strip()
                if line:
                    err_line = line[:160]
                    break
            if not err_line:
                err_line = f"exit={proc.returncode}"
        return {
            "test": rel,
            "status": "pass" if ok else ("crash" if proc.returncode < 0 else "fail"),
            "rc": proc.returncode,
            "dt": dt,
            "err": err_line,
        }
    except subprocess.TimeoutExpired:
        return {"test": rel, "status": "timeout", "rc": -1, "dt": timeout, "err": "TIMEOUT"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default=os.path.expanduser("~/src/aorta/target/aorta"))
    ap.add_argument("--suite", default="parallel", help="parallel | esm | <prefix like path,buffer,fs,events,assert,url,crypto,zlib,http,net,stream,util,os,timers,process>")
    ap.add_argument("--pattern", default=None)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("--jobs", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--json-out", default=None)
    ap.add_argument("--show-failures", type=int, default=20)
    args = ap.parse_args()

    tests = discover_tests(args.suite, args.pattern)
    if args.limit > 0:
        tests = tests[: args.limit]

    t0 = time.monotonic()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = [ex.submit(run_one, args.binary, t, args.timeout) for t in tests]
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())

    elapsed = time.monotonic() - t0
    counts = Counter(r["status"] for r in results)
    total = len(results)
    passed = counts["pass"]
    pct = (100.0 * passed / total) if total else 0.0
    print(f"Node.js [{args.suite}]: {passed}/{total} passed ({pct:.1f}%) | fail={counts['fail']} crash={counts['crash']} timeout={counts['timeout']} | {elapsed:.1f}s")

    by_prefix = defaultdict(lambda: [0, 0])
    err_clusters = Counter()
    for r in results:
        base = os.path.basename(r["test"])
        m = re.match(r"test-([a-z0-9_]+)", base)
        prefix = m.group(1) if m else "other"
        by_prefix[prefix][1] += 1
        if r["status"] == "pass":
            by_prefix[prefix][0] += 1
        else:
            key = re.sub(r"line \d+|:\d+|0x[0-9a-fA-F]+|\b\d+\b", "N", r["err"])[:100]
            err_clusters[key] += 1

    if len(by_prefix) > 1:
        print("\nBy module prefix (top 20):")
        for k, (p, t) in sorted(by_prefix.items(), key=lambda kv: -kv[1][1])[:20]:
            print(f"  {k:20s}: {p:4d}/{t:4d} ({100.0*p/t:5.1f}%)")

    if err_clusters and args.show_failures > 0:
        print(f"\nTop {args.show_failures} failure clusters:")
        for msg, cnt in err_clusters.most_common(args.show_failures):
            print(f"  [{cnt:4d}] {msg}")

    if args.json_out:
        with open(args.json_out, "w") as fh:
            json.dump({"suite": args.suite, "total": total, "passed": passed, "counts": dict(counts), "results": results}, fh, indent=2)


if __name__ == "__main__":
    main()
