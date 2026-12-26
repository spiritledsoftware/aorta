#!/usr/bin/env python3
"""Parallel Node.js official test suite compliance runner for Aorta."""

import argparse
import concurrent.futures
import glob
import json
import os
import re
import resource
import shlex
import signal
import subprocess
import sys
import time
from collections import Counter, defaultdict

NODE_TESTS_ROOT = os.environ.get("NODE_TESTS_DIR") or (
    "/opt/node-tests" if os.path.isdir("/opt/node-tests/test/parallel") else os.path.expanduser("~/src/node-tests")
)

FLAGS_RE = re.compile(r"^//\s*Flags:\s*(.+)$", re.MULTILINE)
INTERNAL_RE = re.compile(r"--expose-internals|require\(['\"]internal/|from\s+['\"]internal/")


def discover_tests(suite: str, pattern: str | None) -> list[str]:
    if suite == "parallel":
        files = sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", "test-*.js")))
        files += sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", "test-*.mjs")))
    elif suite == "esm":
        files = sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/es-module", "test-*.js")))
        files += sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/es-module", "test-*.mjs")))
    else:
        pats = [
            f"test-{suite}.js",
            f"test-{suite}.mjs",
            f"test-{suite}-*.js",
            f"test-{suite}-*.mjs",
        ]
        seen = set()
        files = []
        for p in pats:
            for f in sorted(glob.glob(os.path.join(NODE_TESTS_ROOT, "test/parallel", p))):
                if f not in seen:
                    seen.add(f)
                    files.append(f)

    selected = []
    for f in files:
        base = os.path.basename(f)
        if pattern and pattern not in base:
            continue
        selected.append(f)
    return selected


def parse_test_meta(test_file: str) -> tuple[list[str], bool]:
    try:
        with open(test_file, "r", encoding="utf-8", errors="replace") as fh:
            head = fh.read(4096)
    except OSError:
        return [], False
    is_internal = bool(INTERNAL_RE.search(head))
    flags: list[str] = []
    m = FLAGS_RE.search(head)
    if m:
        try:
            for tok in shlex.split(m.group(1)):
                if tok == "--expose-internals":
                    is_internal = True
                elif tok.startswith("-"):
                    flags.append(tok)
        except ValueError:
            pass
    return flags, is_internal


def _limit_mem():
    if not sys.platform.startswith("linux"):
        return
    try:
        limit = 1536 * 1024 * 1024
        resource.setrlimit(resource.RLIMIT_AS, (limit, limit))
    except (ValueError, OSError):
        pass


def run_one(binary: str, test_file: str, timeout: float, include_internals: bool, worker_id: int) -> dict:
    rel = os.path.relpath(test_file, NODE_TESTS_ROOT)
    flags, is_internal = parse_test_meta(test_file)
    if is_internal and not include_internals:
        return {"test": rel, "status": "skipped_internal", "rc": 0, "dt": 0.0, "err": ""}
    cmd = [binary, *flags, test_file]
    env = os.environ.copy()
    env["TEST_PARALLEL_ID"] = str(worker_id)
    env["TEST_THREAD_ID"] = str(worker_id)
    env["TEST_SERIAL_ID"] = str(worker_id)
    t0 = time.monotonic()
    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        errors="replace",
        cwd=NODE_TESTS_ROOT,
        env=env,
        start_new_session=True,
        preexec_fn=_limit_mem,
    )
    try:
        stdout, stderr = proc.communicate(timeout=timeout)
        dt = time.monotonic() - t0
        ok = proc.returncode == 0
        err_line = ""
        if not ok:
            combined = (stderr or "") + "\n" + (stdout or "")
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
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            try:
                proc.kill()
            except OSError:
                pass
        try:
            proc.communicate(timeout=0.5)
        except Exception:
            pass
        return {"test": rel, "status": "timeout", "rc": -1, "dt": timeout, "err": "TIMEOUT"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default=os.path.expanduser("~/src/aorta/target/aorta"))
    ap.add_argument("--suite", default="parallel", help="parallel | esm | <prefix like path,buffer,fs,events,assert,url,crypto,zlib,http,net,stream,util,os,timers,process>")
    ap.add_argument("--pattern", default=None)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("--jobs", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--include-internals", action="store_true")
    ap.add_argument("--json-out", default=None)
    ap.add_argument("--show-failures", type=int, default=20)
    args = ap.parse_args()
    args.binary = os.path.abspath(args.binary)

    tests = discover_tests(args.suite, args.pattern)
    if args.limit > 0:
        tests = tests[: args.limit]

    t0 = time.monotonic()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = [ex.submit(run_one, args.binary, t, args.timeout, args.include_internals, idx) for idx, t in enumerate(tests)]
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())

    elapsed = time.monotonic() - t0
    counts = Counter(r["status"] for r in results)
    skipped = counts["skipped_internal"]
    total = len(results) - skipped
    passed = counts["pass"]
    pct = (100.0 * passed / total) if total else 0.0
    skip_note = f" skipped_internal={skipped}" if skipped else ""
    print(f"Node.js [{args.suite}]: {passed}/{total} passed ({pct:.1f}%) | fail={counts['fail']} crash={counts['crash']} timeout={counts['timeout']}{skip_note} | {elapsed:.1f}s")

    by_prefix = defaultdict(lambda: [0, 0])
    err_clusters = Counter()
    for r in results:
        if r["status"] == "skipped_internal":
            continue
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
            json.dump({"suite": args.suite, "total": total, "passed": passed, "skipped_internal": skipped, "counts": dict(counts), "results": results}, fh, indent=2)


if __name__ == "__main__":
    main()
