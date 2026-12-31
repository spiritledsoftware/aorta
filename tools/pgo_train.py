#!/usr/bin/env python3
"""Deterministic, self-contained PGO training harness for Aorta.

Runs a fixed set of zero-network workloads under an instrumented
``aorta-pgo-gen`` binary, assigning each invocation a unique
``LLVM_PROFILE_FILE`` and failing if any run errors or leaves a missing/empty
``.profraw``. No external repositories or npm packages are required.
"""

import argparse
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


def make_ts_source() -> str:
    """Generate a self-contained medium-large TypeScript training program."""
    lines = [
        "// Generated deterministic Aorta PGO TypeScript workload.",
        "interface Item { id: number; label: string; score: number; tags: string[]; }",
        "type Num = number;",
        "enum Mode { Add = 1, Mul = 2 }",
        "interface Box<T> { value: T; }",
        "class Counter<T extends number> {",
        "  total: T;",
        "  constructor(public readonly label: string, initial: T) {",
        "    this.total = initial;",
        "  }",
        "  add(v: T): T {",
        "    this.total = (this.total + v) as T;",
        "    return this.total;",
        "  }",
        "}",
    ]
    count = 160
    for i in range(count):
        lines.append(
            f"interface Shape{i} {{ id: Num; a: string; b: Num; c?: boolean; }}"
        )
        lines.append(
            f"function typed{i}(p: Shape{i}, n: Num): Num {{ "
            f"const x: Num = (p.b + n + {i}) | 0; "
            f"let y: Num = (x ^ (p.id + 1)) | 0; "
            f"if ((n & 1) === 0) y = (y + p.a.length) | 0; "
            f"else y = (y + (p.c ? 7 : 3)) | 0; "
            f"return y; }}"
        )
    lines.extend(
        [
            "function buildItems(n: Num): Item[] {",
            "  const out: Item[] = [];",
            "  for (let i: Num = 0; i < n; i++) {",
            "    out.push({ id: i, label: 'item_' + i, score: (i * 1.25) as Num,",
            "      tags: ['a', 'b', 'c'] });",
            "  }",
            "  return out;",
            "}",
            "function runTyped(seed: Num): Num {",
            "  let acc: Num = 0;",
            f"  const base: Shape0 = {{ id: seed, a: 'alpha', b: seed + 3, c: true }};",
            "  for (let r: Num = 0; r < 12; r++) {",
        ]
    )
    for i in range(count):
        lines.append(
            f"    acc = (acc + typed{i}({{ id: {i}, a: 's{i}', b: {i}+r, c: (r + {i}) % 2 === 0 }}, r + seed)) | 0;"
        )
    lines.extend(
        [
            "  }",
            "  return acc;",
            "}",
            "function main(): void {",
            "  const items: Item[] = buildItems(300);",
            "  const counter = new Counter<Num>('items', 0);",
            "  let acc: Num = runTyped(7);",
            "  let hot: Num = 0;",
            "  for (let i: Num = 0; i < 250000; i++) {",
            "    hot = (hot + ((i * 17) ^ (i >>> 3))) | 0;",
            "  }",
            "  acc = (acc + hot) | 0;",
            "  for (let r: Num = 0; r < 24; r++) {",
            "    const text: string = JSON.stringify({ items, r, mode: Mode.Add });",
            "    const parsed = JSON.parse(text) as { items: Item[]; r: Num; mode: Num };",
            "    acc = (acc + parsed.items.length + parsed.r + parsed.mode) | 0;",
            "    for (let i: Num = 0; i < parsed.items.length; i += 20) {",
            "      acc = (acc + parsed.items[i].id + parsed.items[i].label.length) | 0;",
            "    }",
            "  }",
            "  const map: Map<string, Num> = new Map();",
            "  const seen: Set<string> = new Set();",
            "  for (let i: Num = 0; i < 600; i++) {",
            "    const k: string = 'k' + (i % 173);",
            "    map.set(k, (map.get(k) ?? 0) + i);",
            "    seen.add(k);",
            "    if ((i & 3) === 0) map.delete(k);",
            "  }",
            "  for (const [k, v] of map) acc = (acc + v + k.length) | 0;",
            "  acc = (acc + seen.size) | 0;",
            "  const s: string = 'Aorta 中文 😀 TypeScript '.repeat(40);",
            "  for (let i: Num = 0; i < 120; i++) {",
            "    const sl: string = s.slice(i % 20, 360 + (i % 40));",
            "    acc = (acc + sl.length + sl.indexOf('中文') + sl.split(' ').length) | 0;",
            "  }",
            "  acc = counter.add(acc as Num) as Num;",
            "  console.log('pgo_workload_ts', (acc | 0));",
            "}",
            "main();",
        ]
    )
    return "\n".join(lines) + "\n"


def build_workloads(ts_path: Path, esm_entry: Path):
    return [
        ("engine_js", ["tools/pgo_workload.js"]),
        ("engine_ts", [str(ts_path)]),
        ("engine_esm", [str(esm_entry)]),
        (
            "exit_zero",
            [
                "-e",
                'try { process.exit(0); } catch (e) { console.log("BAD_CATCH"); } '
                'finally { console.log("BAD_FINALLY"); }',
            ],
        ),
        ("bench_02_fib", ["bench/02_fib.js"]),
        ("bench_03_sieve", ["bench/03_sieve.js"]),
        ("bench_06_prop_ic", ["bench/06_prop_ic.js"]),
        ("bench_07_array_ops", ["bench/07_array_ops.js"]),
        ("bench_08_json", ["bench/08_json.js"]),
        ("bench_09_gc_churn", ["bench/09_gc_churn.js"]),
        ("micro_06_poly_shapes_class", ["bench/oss/micro/06_poly_shapes_class.mjs"]),
        ("micro_14_math_date_url", ["bench/oss/micro/14_math_date_url.mjs"]),
        ("js_ast_walk", ["bench/jetstream/js_ast_walk.js"]),
        ("js_closure_gc", ["bench/jetstream/js_closure_gc.js"]),
        ("js_string_regexp", ["bench/jetstream/js_string_regexp.js"]),
    ]


def fail(msg: str):
    print(f"pgo_train: ERROR: {msg}", file=sys.stderr, flush=True)
    sys.exit(1)


def configure_stdio() -> None:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            try:
                stream.reconfigure(encoding="utf-8", errors="replace")
            except (AttributeError, OSError, ValueError):
                pass


def main() -> int:
    configure_stdio()
    default_bin = REPO_ROOT / "target" / (
        "aorta-pgo-gen.exe" if os.name == "nt" else "aorta-pgo-gen"
    )
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", default=str(default_bin), help="instrumented aorta-pgo-gen binary")
    parser.add_argument(
        "--profraw-dir",
        default=str(REPO_ROOT / "target" / "pgo-profraw"),
        help="output directory for .profraw files",
    )
    parser.add_argument("--timeout", type=float, default=90.0, help="per-workload timeout in seconds")
    args = parser.parse_args()

    binary = Path(args.binary).resolve()
    if not binary.is_file():
        fail(f"binary not found: {binary}")
    if os.name != "nt" and not os.access(binary, os.X_OK):
        fail(f"binary is not executable: {binary}")

    profraw_dir = Path(args.profraw_dir).resolve()
    profraw_dir.mkdir(parents=True, exist_ok=True)
    for stale in profraw_dir.glob("*.profraw"):
        try:
            stale.unlink()
        except OSError as exc:
            fail(f"cannot remove stale profraw {stale}: {exc}")

    with tempfile.TemporaryDirectory(prefix="aorta-pgo-ts-") as temp_dir:
        ts_path = Path(temp_dir) / "pgo_workload.ts"
        ts_path.write_text(make_ts_source(), encoding="utf-8")
        esm_dep = Path(temp_dir) / "pgo_esm_dep.mjs"
        esm_entry = Path(temp_dir) / "pgo_esm_entry.mjs"
        esm_dep.write_text(
            "export function add(a, b) { return a + b; }\n"
            "export const tag = 'esm-dep';\n",
            encoding="utf-8",
        )
        esm_entry.write_text(
            "import { add, tag } from './pgo_esm_dep.mjs';\n"
            "let acc = 0;\n"
            "for (let i = 0; i < 2000; i++) acc = (acc + add(i, i + 1)) | 0;\n"
            "if (acc === 0 || tag.length !== 7) throw new Error('esm workload failed');\n",
            encoding="utf-8",
        )

        workloads = build_workloads(ts_path, esm_entry)
        total_start = time.perf_counter()
        total_bytes = 0
        profraw_files = []
        print(
            f"pgo_train: binary={binary} profraw_dir={profraw_dir} workloads={len(workloads)}",
            flush=True,
        )

        for index, (name, wl_args) in enumerate(workloads, start=1):
            profraw_path = profraw_dir / f"{index:02d}_{name}.profraw"
            cmd = [str(binary)] + wl_args
            env = os.environ.copy()
            env["LLVM_PROFILE_FILE"] = str(profraw_path)
            t0 = time.perf_counter()
            try:
                proc = subprocess.run(
                    cmd,
                    cwd=str(REPO_ROOT),
                    env=env,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    timeout=args.timeout,
                )
            except subprocess.TimeoutExpired:
                fail(f"{name}: timeout after {args.timeout:.1f}s (cmd: {' '.join(cmd)})")
            elapsed = time.perf_counter() - t0
            if proc.returncode != 0:
                out = proc.stdout.decode("utf-8", "replace")[-2000:]
                err = proc.stderr.decode("utf-8", "replace")[-4000:]
                fail(
                    f"{name}: exit code {proc.returncode} (cmd: {' '.join(cmd)})\n"
                    f"--- stdout ---\n{out}\n--- stderr ---\n{err}"
                )
            if not profraw_path.is_file():
                fail(f"{name}: missing .profraw file {profraw_path}")
            size = profraw_path.stat().st_size
            if size <= 0:
                fail(f"{name}: empty .profraw file {profraw_path} (0 bytes)")
            if name == "exit_zero":
                # Explicit regression guard: try/catch/finally must not run and
                # process.exit(0) must flush a non-empty .profraw.
                if proc.stdout:
                    fail(
                        "exit_zero: process.exit(0) unexpectedly wrote stdout: "
                        f"{proc.stdout[:200]!r}"
                    )
            total_bytes += size
            profraw_files.append(profraw_path)
            print(
                f"[{index:2d}/{len(workloads)}] {name:28s} {elapsed:6.2f}s  {size:>10,d} B",
                flush=True,
            )

        if not profraw_files:
            fail("no workloads produced a .profraw file")
        total_elapsed = time.perf_counter() - total_start
        print(
            f"pgo_train: {len(profraw_files)} workloads, {total_bytes:,d} bytes of .profraw, "
            f"{total_elapsed:.2f}s total",
            flush=True,
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
