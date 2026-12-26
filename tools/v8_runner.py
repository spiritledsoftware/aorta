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
    "opt-proto-seq", "protector-cell", "bugs",
}

# Tests explicitly marked expected-FAIL or d8-only in upstream V8 test/mjsunit/mjsunit.status
# (e.g. non-i18n broken case folding, d8 --isolate teardown, d8 missing data: URL Wasm loader).
V8_STATUS_EXCLUDED = {
    "es6/unicode-regexp-ignore-case-noi18n.js",
    "regress/wasm/regress-500890918.js",
    "regress/regress-572815316.js",
}

NATIVE_SYNTAX_RE = re.compile(r"(?:^|[^A-Za-z0-9_$])%[A-Za-z_][A-Za-z0-9_]*\s*\(", re.MULTILINE)
FLAGS_RE = re.compile(r"^//\s*Flags:\s*(.+)$", re.MULTILINE)
FILES_RE = re.compile(r"^//\s*Files:\s*(.+)$", re.MULTILINE)
ENV_RE = re.compile(r"^//\s*Environment Variables:\s*(.+)$", re.MULTILINE)
MODULE_RE = re.compile(r"^//\s*MODULE\b", re.MULTILINE)
D8_LOAD_RE = re.compile(r"(?:^|[^A-Za-z0-9_$.])load\s*\(\s*['\"]", re.MULTILINE)
V8_EMBEDDER_TOKENS = (
    "WebAssembly", "createExternalizableString", "createExternalizableTwoByteString",
    "externalizeString", "d8.", "Realm.", "Worker(", "async_hooks",
    "getV8Statistics", "readbuffer(", "cputracemark", "triggerAssertFalse",
    "triggerCheckFalse", "getGlobal(", "JS_BUNDLE_MODULE:",
    "--enable-experimental-regexp-engine", "new version()", "wasm-module-builder.js",
)


def parse_test_headers(test_file: str) -> tuple[list[str], list[str], dict[str, str], bool]:
    """Extract `// Flags:`, `// Files:`, `// Environment Variables:`, and `// MODULE` directives."""
    flags: list[str] = []
    helper_files: list[str] = []
    env_vars: dict[str, str] = {}
    is_module = False
    try:
        with open(test_file, "r", errors="ignore") as fh:
            head = fh.read(8192)
    except OSError:
        return flags, helper_files, env_vars, is_module

    if MODULE_RE.search(head):
        is_module = True

    for m in FLAGS_RE.finditer(head):
        try:
            flags.extend(shlex.split(m.group(1)))
        except ValueError:
            flags.extend(m.group(1).split())

    for m in ENV_RE.finditer(head):
        try:
            pairs = shlex.split(m.group(1))
        except ValueError:
            pairs = m.group(1).split()
        for pair in pairs:
            if "=" in pair:
                k, v = pair.split("=", 1)
                if k:
                    env_vars[k] = v

    for m in FILES_RE.finditer(head):
        for raw in m.group(1).split():
            cand = os.path.join(V8_REPO_ROOT, raw)
            if not os.path.isfile(cand):
                cand = os.path.join(MJSUNIT_ROOT, raw)
            if not os.path.isfile(cand):
                cand = os.path.join(os.path.dirname(test_file), raw)
            if not os.path.isfile(cand):
                cand = os.path.join(V8_REPO_ROOT, raw)
            if cand not in helper_files:
                helper_files.append(cand)

    return flags, helper_files, env_vars, is_module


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
        if rel in V8_STATUS_EXCLUDED:
            skipped_v8_embedder += 1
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
            if any(tok in txt for tok in V8_EMBEDDER_TOKENS) or D8_LOAD_RE.search(txt):
                skipped_v8_embedder += 1
                continue
        selected.append(f)
    return selected, skipped_v8_embedder


def run_one(binary: str, test_file: str, timeout: float, allow_natives: bool) -> dict:
    rel = os.path.relpath(test_file, MJSUNIT_ROOT)
    flags, helper_files, env_vars, header_is_module = parse_test_headers(test_file)

    cmd = [binary]
    need_natives = allow_natives or ("--allow-natives-syntax" in flags)
    need_gc = ("--expose-gc" in flags) or ("--expose_gc" in flags)
    need_module = header_is_module or ("--module" in flags) or test_file.endswith(".mjs")
    expect_throws = "--throws" in flags
    no_fail = "--no-fail" in flags
    disallow_codegen = "--disallow-code-generation-from-strings" in flags
    js_iter_includes = "--js-iterator-includes" in flags
    random_seed: str | None = None
    for idx, fl in enumerate(flags):
        if fl.startswith("--random-seed="):
            random_seed = fl.split("=", 1)[1]
        elif fl == "--random-seed" and idx + 1 < len(flags):
            random_seed = flags[idx + 1]

    if need_natives:
        cmd.append("--allow-natives-syntax")
    if need_gc:
        cmd.append("--expose-gc")
    if disallow_codegen:
        cmd.append("--disallow-code-generation-from-strings")
    if js_iter_includes:
        cmd.append("--js-iterator-includes")
    if random_seed is not None:
        cmd.append(f"--random-seed={random_seed}")

    cmd.append(MJSUNIT_JS)
    cmd.extend(helper_files)
    if need_module:
        cmd.append("--module")
    cmd.append(test_file)

    run_env = None
    if env_vars:
        run_env = os.environ.copy()
        run_env.update(env_vars)

    t0 = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
            text=True,
            errors="replace",
            env=run_env,
        )
        dt = time.monotonic() - t0
        if proc.returncode < 0:
            ok = False
        elif no_fail:
            ok = True
        elif expect_throws:
            ok = proc.returncode != 0
        else:
            ok = proc.returncode == 0
        err_line = ""
        if not ok:
            if expect_throws and proc.returncode == 0:
                err_line = "Expected uncaught exception (--throws), exited 0"
            else:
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
