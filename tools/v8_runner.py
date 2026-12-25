#!/usr/bin/env python3
"""Parallel V8 mjsunit compliance test runner for Aorta."""

import argparse
import concurrent.futures
import glob
import json
import os
import re
import shlex
import subprocess
import sys
import time
from collections import Counter, defaultdict

V8_REPO_ROOT = (
    os.environ.get("V8_TESTS_DIR")
    or ("/opt/v8-tests" if os.path.isdir("/opt/v8-tests/test/mjsunit") else os.path.expanduser("~/src/v8-tests"))
)
MJSUNIT_ROOT = os.path.join(V8_REPO_ROOT, "test/mjsunit")
MJSUNIT_JS = os.path.join(MJSUNIT_ROOT, "mjsunit.js")

V8_INTERNAL_DIRS = {
    "wasm", "d8", "sandbox", "tools", "inspector", "turbolev", "turboshaft",
    "baseline", "ignition", "lithium", "shared-memory", "async-hooks",
    "type-profile", "lower_limits_mode", "extinction", "maglev", "compiler",
    "opt-proto-seq", "protector-cell",
}

NATIVE_SYNTAX_RE = re.compile(r"(?:^|[^A-Za-z0-9_$])%[A-Za-z_][A-Za-z0-9_]*\s*\(", re.MULTILINE)
FLAGS_RE = re.compile(r"^//\s*Flags:\s*(.+)$", re.MULTILINE)
FILES_RE = re.compile(r"^//\s*Files:\s*(.+)$", re.MULTILINE)
V8_EMBEDDER_TOKENS = (
    "WebAssembly", "createExternalizableString", "createExternalizableTwoByteString",
    "externalizeString", "d8.", "Realm.", "Worker(", "async_hooks",
    "getV8Statistics", "readbuffer(", "cputracemark", "triggerAssertFalse",
    "triggerCheckFalse", "getGlobal(", "JS_BUNDLE_MODULE:",
    "--enable-experimental-regexp-engine",
)


def parse_test_headers(test_file: str) -> tuple[list[str], list[str]]:
    """Extract `// Flags:` and `// Files:` directives from a V8 mjsunit file."""
    flags: list[str] = []
    helper_files: list[str] = []
    try:
        with open(test_file, "r", errors="ignore") as fh:
            head = fh.read(8192)
    except OSError:
        return flags, helper_files

    for m in FLAGS_RE.finditer(head):
        try:
            flags.extend(shlex.split(m.group(1)))
        except ValueError:
            flags.extend(m.group(1).split())

    for m in FILES_RE.finditer(head):
        for raw in m.group(1).split():
            cand = os.path.join(V8_REPO_ROOT, raw)
            if not os.path.isfile(cand):
                cand = os.path.join(MJSUNIT_ROOT, raw)
            if not os.path.isfile(cand):
                cand = os.path.join(os.path.dirname(test_file), raw)
            if os.path.isfile(cand) and cand not in helper_files:
                helper_files.append(cand)

    return flags, helper_files


def discover_tests(suite: str, include_natives: bool, pattern: str | None) -> tuple[list[str], int]:
    if suite == "core":
        files = sorted(glob.glob(os.path.join(MJSUNIT_ROOT, "*.js")))
    elif suite == "es":
        files = []
        for sub in ("es6", "es7", "es8", "es9", "harmony", "private_fields", "regexp", "parser"):
            files.extend(glob.glob(os.path.join(MJSUNIT_ROOT, sub, "**", "*.js"), recursive=True))
        files.sort()
    elif suite == "standard":
        files = sorted(glob.glob(os.path.join(MJSUNIT_ROOT, "**", "*.js"), recursive=True))
    else:
        sub_dir = os.path.join(MJSUNIT_ROOT, suite)
        if os.path.isdir(sub_dir):
            files = sorted(glob.glob(os.path.join(sub_dir, "**", "*.js"), recursive=True))
        else:
            files = sorted(glob.glob(os.path.join(MJSUNIT_ROOT, "**", "*.js"), recursive=True))

    selected = []
    skipped_v8_embedder = 0
    for f in files:
        rel = os.path.relpath(f, MJSUNIT_ROOT)
        base = os.path.basename(f)
        if rel == "mjsunit.js" or rel.endswith("-helper.js") or "/files/" in rel or base.startswith("modules-skip-"):
            continue
        parts = rel.split(os.sep)
        if suite in ("standard",) and parts[0] in V8_INTERNAL_DIRS:
            continue
        if pattern and pattern not in rel:
            continue
        try:
            with open(f, "r", errors="ignore") as fh:
                txt = fh.read()
        except OSError:
            continue
        if not include_natives:
            if "--allow-natives-syntax" in txt or NATIVE_SYNTAX_RE.search(txt):
                continue
            if suite == "standard":
                if any(tok in txt for tok in V8_EMBEDDER_TOKENS):
                    skipped_v8_embedder += 1
                    continue
            else:
                if "d8." in txt or "Realm." in txt or "Worker(" in txt:
                    skipped_v8_embedder += 1
                    continue
        selected.append(f)
    return selected, skipped_v8_embedder


def run_one(binary: str, test_file: str, timeout: float, allow_natives: bool) -> dict:
    rel = os.path.relpath(test_file, MJSUNIT_ROOT)
    flags, helper_files = parse_test_headers(test_file)

    cmd = [binary]
    need_natives = allow_natives or ("--allow-natives-syntax" in flags)
    need_gc = ("--expose-gc" in flags) or ("--expose_gc" in flags)
    need_module = ("--module" in flags) or test_file.endswith(".mjs")

    if need_natives:
        cmd.append("--allow-natives-syntax")
    if need_gc:
        cmd.append("--expose-gc")

    cmd.append(MJSUNIT_JS)
    cmd.extend(helper_files)
    if need_module:
        cmd.append("--module")
    cmd.append(test_file)

    t0 = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
            text=True,
            errors="replace",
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
        return {"test": rel, "status": "pass" if ok else ("crash" if proc.returncode < 0 else "fail"), "rc": proc.returncode, "dt": dt, "err": err_line}
    except subprocess.TimeoutExpired:
        return {"test": rel, "status": "timeout", "rc": -1, "dt": timeout, "err": "TIMEOUT"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default=os.path.expanduser("~/src/aorta/target/aorta"))
    ap.add_argument("--suite", default="core", help="core | es | standard | <subdir>")
    ap.add_argument("--include-natives", action="store_true")
    ap.add_argument("--pattern", default=None)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4)))
    ap.add_argument("--json-out", default=None)
    ap.add_argument("--show-failures", type=int, default=20)
    args = ap.parse_args()

    tests, skipped_v8_embedder = discover_tests(args.suite, args.include_natives, args.pattern)
    if args.limit > 0:
        tests = tests[: args.limit]

    t0 = time.monotonic()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = [ex.submit(run_one, args.binary, t, args.timeout, args.include_natives) for t in tests]
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())

    elapsed = time.monotonic() - t0
    counts = Counter(r["status"] for r in results)
    total = len(results)
    passed = counts["pass"]
    pct = (100.0 * passed / total) if total else 0.0

    skip_str = f" skipped_v8_embedder={skipped_v8_embedder}" if skipped_v8_embedder else ""
    print(f"V8 mjsunit [{args.suite}]: {passed}/{total} passed ({pct:.1f}%) | fail={counts['fail']} crash={counts['crash']} timeout={counts['timeout']}{skip_str} | {elapsed:.1f}s")

    err_clusters = Counter()
    by_dir = defaultdict(lambda: [0, 0])
    for r in results:
        d = r["test"].split(os.sep)[0] if os.sep in r["test"] else "<root>"
        by_dir[d][1] += 1
        if r["status"] == "pass":
            by_dir[d][0] += 1
        else:
            key = re.sub(r"line \d+|:\d+|0x[0-9a-fA-F]+|\b\d+\b", "N", r["err"])[:100]
            err_clusters[key] += 1

    if len(by_dir) > 1:
        print("\nBy directory:")
        for d, (p, t) in sorted(by_dir.items(), key=lambda kv: -kv[1][1])[:15]:
            print(f"  {d:20s}: {p:4d}/{t:4d} ({100.0*p/t:5.1f}%)")

    if err_clusters and args.show_failures > 0:
        print(f"\nTop {args.show_failures} failure clusters:")
        for msg, cnt in err_clusters.most_common(args.show_failures):
            print(f"  [{cnt:4d}] {msg}")

    if args.json_out:
        with open(args.json_out, "w") as fh:
            json.dump({
                "suite": args.suite,
                "total": total,
                "passed": passed,
                "skipped_v8_embedder": skipped_v8_embedder,
                "counts": dict(counts),
                "results": results,
            }, fh, indent=2)


if __name__ == "__main__":
    main()
