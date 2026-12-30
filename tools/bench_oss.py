#!/usr/bin/env python3
"""
Aorta OSS Workload Benchmark Suite
==================================
Reproducible 11-workload benchmark harness comparing Aorta against Bun and Node.js
on real-world npm packages (TypeScript, Acorn, Prettier, Zod, Marked, Hono, Ajv,
Lodash) and targeted micro-workloads, modeled on tools/bench_release.py.

Workloads:
  rw01_tsc_opencode_project  - Real `tsc --noEmit` on pinned opencode-adaptive-thinking
  rw02_ts_transpile          - TypeScript compiler API load + createSourceFile + transpileModule
  rw03_acorn_parse           - Acorn parse of lodash.js (~500 KB JS bundle)
  rw04_prettier_format       - Prettier format of an ~80 KB TypeScript file
  rw05_zod_validate          - Zod nested schema validation (8,000 order records)
  rw06_marked_md             - Marked Markdown rendering (~300 KB document)
  rw08_hono_app              - Hono multi-route app with middleware (3,000 requests)
  rw09_ajv_validate          - Ajv JSON Schema compile + 50,000 validations
  rw10_lodash_cjs            - Lodash CJS load + collection operations (10,000 rows)
  micro_06_poly_shapes_class - Polymorphic 4-shape classes & property access
  micro_14_math_date_url     - Math.* + Date.toISOString() + WHATWG URL parse

Methodology:
  - Direct resolved binaries (mise which + realpath, falling back to which + realpath)
  - Sequential runs with /usr/bin/time (-l macOS / -v Linux) for wall time & peak RSS
  - Empty startup (`-e ""`) measured separately
  - Strict byte-for-byte stdout parity against Node.js; any mismatch or runtime failure
    causes a non-zero exit code
"""

import argparse
import datetime
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import time

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH_DIR = os.path.join(REPO_ROOT, "bench", "oss")
FIXTURES_DIR = os.path.join(BENCH_DIR, ".fixtures")
FIXTURE_TS = os.path.join(FIXTURES_DIR, "10_ts_strip_large.ts")
REPOS_DIR = os.path.join(BENCH_DIR, ".repos")
OPENCODE_REPO = os.path.join(REPOS_DIR, "opencode-adaptive-thinking")
OPENCODE_URL = "https://github.com/ian-pascoe/opencode-adaptive-thinking.git"
OPENCODE_SHA = "719bbd76a4bef4e60ef5848638df57ae8f82c404"
TSC_BIN = os.path.join(BENCH_DIR, "node_modules", "typescript", "bin", "tsc")
DEFAULT_AORTA = os.path.join(REPO_ROOT, "target", "aorta")

RUNTIME_ORDER = ["aorta", "aorta_nojit", "bun", "node"]

WORKLOADS = [
    {
        "id": "rw01_tsc_opencode_project",
        "file": "rw01_tsc_opencode_project",
        "kind": "tsc",
        "timeout": 120,
        "desc": "Real tsc --noEmit on opencode-adaptive-thinking@719bbd76",
    },
    {
        "id": "rw02_ts_transpile",
        "file": "rw02_ts_transpile.mjs",
        "timeout": 60,
        "needs_fixture": True,
        "desc": "TypeScript compiler API createSourceFile + transpileModule (~220 KB TS)",
    },
    {
        "id": "rw03_acorn_parse",
        "file": "rw03_acorn_parse.mjs",
        "timeout": 45,
        "desc": "Acorn parse of lodash.js (~500 KB JS bundle)",
    },
    {
        "id": "rw04_prettier_format",
        "file": "rw04_prettier_format.mjs",
        "timeout": 60,
        "needs_fixture": True,
        "desc": "Prettier format of an ~80 KB TypeScript file",
    },
    {
        "id": "rw05_zod_validate",
        "file": "rw05_zod_validate.mjs",
        "timeout": 45,
        "desc": "Zod nested schema validation (8,000 order records)",
    },
    {
        "id": "rw06_marked_md",
        "file": "rw06_marked_md.mjs",
        "timeout": 45,
        "desc": "Marked Markdown rendering (~300 KB document)",
    },
    {
        "id": "rw08_hono_app",
        "file": "rw08_hono_app.mjs",
        "timeout": 45,
        "desc": "Hono multi-route app with middleware (3,000 requests)",
    },
    {
        "id": "rw09_ajv_validate",
        "file": "rw09_ajv_validate.mjs",
        "timeout": 45,
        "desc": "Ajv JSON Schema compile + 50,000 validations",
    },
    {
        "id": "rw10_lodash_cjs",
        "file": "rw10_lodash_cjs.cjs",
        "timeout": 45,
        "desc": "Lodash CJS load + collection workload (10,000 rows)",
    },
    {
        "id": "micro_06_poly_shapes_class",
        "file": "micro/06_poly_shapes_class.mjs",
        "timeout": 45,
        "desc": "Polymorphic 4-shape classes & property access (200k objects x5)",
    },
    {
        "id": "micro_14_math_date_url",
        "file": "micro/14_math_date_url.mjs",
        "timeout": 45,
        "desc": "Math.* + Date.toISOString() + WHATWG URL parse",
    },
]

IS_MACOS = platform.system() == "Darwin"
HAS_USR_BIN_TIME = os.path.isfile("/usr/bin/time") and os.access("/usr/bin/time", os.X_OK)
TIME_CMD = (["/usr/bin/time", "-l"] if IS_MACOS else ["/usr/bin/time", "-v"]) if HAS_USR_BIN_TIME else []


def resolve_binary(name: str, explicit: str | None = None) -> str | None:
    if explicit:
        return os.path.realpath(explicit) if (os.path.isfile(explicit) and os.access(explicit, os.X_OK)) else None
    # Prefer mise which to bypass shim latency completely
    if shutil.which("mise"):
        try:
            p = subprocess.run(["mise", "which", name], capture_output=True, text=True, timeout=5)
            if p.returncode == 0 and p.stdout.strip() and os.path.exists(p.stdout.strip()):
                return os.path.realpath(p.stdout.strip())
        except Exception:
            pass
    found = shutil.which(name)
    return os.path.realpath(found) if found else None


def get_version(kind: str, path: str) -> str:
    try:
        if kind == "aorta":
            p = subprocess.run(["git", "-C", REPO_ROOT, "rev-parse", "--short", "HEAD"], capture_output=True, text=True, timeout=5)
            sha = p.stdout.strip() if p.returncode == 0 else "dev"
            return f"pure-blood ({sha})"
        p = subprocess.run([path, "-v"], capture_output=True, text=True, timeout=5)
        out = (p.stdout or p.stderr).strip().splitlines()[0]
        return out.strip()
    except Exception:
        return "unknown"


def get_system_info() -> dict:
    info = {
        "os": f"{platform.system()} {platform.release()}",
        "arch": platform.machine(),
        "cpu": platform.processor() or platform.machine(),
        "cores": os.cpu_count() or 0,
        "ram_gb": 0.0,
        "timestamp_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    if IS_MACOS:
        try:
            info["cpu"] = subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
            mem = int(subprocess.check_output(["sysctl", "-n", "hw.memsize"], text=True).strip())
            info["ram_gb"] = round(mem / (1024 ** 3), 1)
            ver = subprocess.check_output(["sw_vers", "-productVersion"], text=True).strip()
            info["os"] = f"macOS {ver}"
        except Exception:
            pass
    elif os.path.isfile("/proc/meminfo"):
        try:
            with open("/proc/meminfo", "r", encoding="utf-8") as fp:
                for line in fp:
                    if line.startswith("MemTotal:"):
                        kb = int(line.split()[1])
                        info["ram_gb"] = round(kb / (1024 ** 2), 1)
                        break
        except Exception:
            pass
    return info


# ---------- Setup ----------

def npm_or_bun_install(cwd: str, label: str) -> None:
    npm = shutil.which("npm")
    bun = shutil.which("bun")
    errors = []
    if npm:
        print(f"[setup] npm install ({label})", flush=True)
        r = subprocess.run([npm, "install", "--no-audit", "--no-fund"], cwd=cwd)
        if r.returncode == 0:
            return
        errors.append(f"npm rc={r.returncode}")
    if bun:
        print(f"[setup] bun install ({label})", flush=True)
        r = subprocess.run([bun, "install"], cwd=cwd)
        if r.returncode == 0:
            return
        errors.append(f"bun rc={r.returncode}")
    raise RuntimeError(f"dependency install failed for {label}: {', '.join(errors) or 'no npm or bun found'}")


def generate_fixture() -> None:
    os.makedirs(FIXTURES_DIR, exist_ok=True)
    # Exact generator from the original micro probe 10 (10_ts_strip_large.ts).
    ts_parts = ["export interface BaseRecord<T extends Record<string, unknown>> { id: number; payload: T; tags?: ReadonlyArray<string>; }\n"]
    ts_parts.append("export type Result<T, E = Error> = { ok: true; value: T } | { ok: false; error: E };\n")
    for i in range(1200):
        ts_parts.append(f"""
export interface Model_{i}<K extends string = string> extends BaseRecord<{{ key: K; idx: number }}> {{
  readonly code_{i}: number;
  label_{i}?: string | null;
}}
export function compute_{i}<T extends number>(a: T, b: number = {i % 17}): Result<number, string> {{
  const v: number = ((((a + b) * 3) ^ (b + 1)) + ({i} & 31)) as number;
  const fn = (x: number, y: number): number => ((x + y) > 0 ? (x - y) : (y - x));
  return {{ ok: true, value: fn(v, {i % 7}) }};
}}
""")
    ts_parts.append("""
let total: number = 0;
for (let i: number = 0; i < 1000; i++) {
  const r = compute_0<number>(i, i & 7);
  if (r.ok) total += r.value;
}
console.log(total, compute_1199(42).ok);
""")
    text = "".join(ts_parts)
    with open(FIXTURE_TS, "w", encoding="utf-8", newline="\n") as fp:
        fp.write(text)
    print(f"[setup] generated {os.path.relpath(FIXTURE_TS, REPO_ROOT)} ({len(text)} bytes)", flush=True)


def setup_opencode_repo() -> None:
    os.makedirs(REPOS_DIR, exist_ok=True)
    if not os.path.isdir(os.path.join(OPENCODE_REPO, ".git")):
        if os.path.exists(OPENCODE_REPO):
            shutil.rmtree(OPENCODE_REPO)
        print(f"[setup] git clone {OPENCODE_URL}", flush=True)
        subprocess.run(["git", "clone", OPENCODE_URL, OPENCODE_REPO], check=True)

    head = ""
    r = subprocess.run(["git", "-C", OPENCODE_REPO, "rev-parse", "HEAD"], capture_output=True, text=True)
    if r.returncode == 0:
        head = r.stdout.strip()
    if head != OPENCODE_SHA:
        print(f"[setup] checkout {OPENCODE_SHA}", flush=True)
        r = subprocess.run(["git", "-C", OPENCODE_REPO, "checkout", "--force", OPENCODE_SHA], capture_output=True, text=True)
        if r.returncode != 0:
            subprocess.run(["git", "-C", OPENCODE_REPO, "fetch", "origin", OPENCODE_SHA], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run(["git", "-C", OPENCODE_REPO, "fetch", "--all", "--tags"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run(["git", "-C", OPENCODE_REPO, "checkout", "--force", OPENCODE_SHA], check=True)

    repo_nm = os.path.join(OPENCODE_REPO, "node_modules")
    if not os.path.isdir(repo_nm):
        npm_or_bun_install(OPENCODE_REPO, "opencode-adaptive-thinking")

    # Ensure @types/node is available so `tsc --noEmit` produces exact parity.
    if not os.path.isdir(os.path.join(repo_nm, "@types", "node")):
        print("[setup] installing @types/node for opencode-adaptive-thinking", flush=True)
        npm = shutil.which("npm")
        bun = shutil.which("bun")
        errors = []
        installed = False
        if npm:
            r = subprocess.run([npm, "install", "--no-audit", "--no-fund", "--no-save", "@types/node"], cwd=OPENCODE_REPO)
            if r.returncode == 0:
                installed = True
            else:
                errors.append(f"npm rc={r.returncode}")
        if not installed and bun:
            r = subprocess.run([bun, "add", "--no-save", "@types/node"], cwd=OPENCODE_REPO)
            if r.returncode == 0:
                installed = True
            else:
                errors.append(f"bun rc={r.returncode}")
        if not installed:
            raise RuntimeError(f"cannot install @types/node: {', '.join(errors) or 'neither npm nor bun found'}")


def run_setup() -> None:
    if not os.path.isfile(os.path.join(BENCH_DIR, "package.json")):
        raise RuntimeError(f"missing {os.path.join(BENCH_DIR, 'package.json')}")
    npm_or_bun_install(BENCH_DIR, "bench/oss")
    generate_fixture()
    setup_opencode_repo()
    print("[setup] complete", flush=True)


# ---------- Workload commands ----------

def runtime_cmd(rt: str, bins: dict, trace_jit_stats: bool) -> list[str]:
    if rt == "aorta":
        cmd = [bins["aorta"]]
        if trace_jit_stats:
            cmd.append("--trace-jit-stats")
        return cmd
    if rt == "aorta_nojit":
        cmd = [bins["aorta"], "--no-jit"]
        if trace_jit_stats:
            cmd.append("--trace-jit-stats")
        return cmd
    if rt == "bun":
        return [bins["bun"]]
    if rt == "node":
        return [bins["node"]]
    raise ValueError(f"unknown runtime {rt}")


def workload_command(w: dict, rt_cmd: list[str]) -> tuple[list[str], str]:
    if w.get("kind") == "tsc":
        cmd = rt_cmd + [TSC_BIN, "--noEmit", "-p", os.path.join(OPENCODE_REPO, "tsconfig.json")]
        return cmd, OPENCODE_REPO
    path = os.path.join(BENCH_DIR, w["file"])
    return rt_cmd + [path], BENCH_DIR


def preflight(workloads: list[dict]) -> list[str]:
    missing = []
    needs_nm = any(w.get("kind") == "tsc" or not w["id"].startswith("micro_") for w in workloads)
    if needs_nm and not os.path.isdir(os.path.join(BENCH_DIR, "node_modules", "typescript")):
        missing.append("bench/oss/node_modules (run: python3 tools/bench_oss.py --setup)")
    if any(w.get("kind") == "tsc" for w in workloads):
        if not os.path.isfile(TSC_BIN):
            missing.append("bench/oss/node_modules/typescript/bin/tsc")
        if not os.path.isfile(os.path.join(OPENCODE_REPO, "tsconfig.json")):
            missing.append("bench/oss/.repos/opencode-adaptive-thinking/tsconfig.json")
    if any(w.get("needs_fixture") for w in workloads):
        if not os.path.isfile(FIXTURE_TS):
            missing.append("bench/oss/.fixtures/10_ts_strip_large.ts")
    if missing:
        print("ERROR: missing benchmark assets:", flush=True)
        for m in missing:
            print(f"  - {m}", flush=True)
    return missing


# ---------- Measurement ----------

def parse_rss_mb(stderr_text: str) -> float:
    if IS_MACOS:
        m = re.search(r"(\d+)\s+maximum resident set size", stderr_text)
        if m:
            return int(m.group(1)) / (1024.0 * 1024.0)
    else:
        m = re.search(r"Maximum resident set size \(kbytes\):\s*(\d+)", stderr_text)
        if m:
            return int(m.group(1)) / 1024.0
    return 0.0


_MACOS_TIME_LINE = re.compile(
    r"^\s*\d+(?:\.\d+)?\s+(?:real|user|sys|maximum resident|average|page|swaps|block|messages|signals|voluntary|involuntary|instructions|cycles|peak memory)\b",
    re.IGNORECASE,
)
_LINUX_TIME_LINE = re.compile(
    r"^\s*(?:Command being timed|User time|System time|Percent of CPU|Elapsed \(wall clock\)|Average|Maximum resident|Major|Minor|Voluntary|Involuntary|Swaps|File system|Socket|Signals|Page size|Exit status)\b.*:",
    re.IGNORECASE,
)


def clean_error_lines(stderr_text: str) -> list[str]:
    out = []
    for line in stderr_text.splitlines():
        s = line.strip()
        if not s:
            continue
        if _MACOS_TIME_LINE.match(line) or _LINUX_TIME_LINE.match(line):
            continue
        if s.startswith("[jit-stats]"):
            continue
        out.append(s)
    return out


def extract_jit_stats(stderr_text: str) -> list[str]:
    return [line.strip() for line in stderr_text.splitlines() if line.strip().startswith("[jit-stats]")]


def measure(cmd: list[str], cwd: str, runs: int, timeout: int, capture_jit_stats: bool = False) -> dict:
    times = []
    rsses = []
    stdout_samples = []
    jit_stats = []
    for _ in range(max(1, runs)):
        t0 = time.perf_counter()
        try:
            proc = subprocess.run(
                [*TIME_CMD, *cmd],
                cwd=cwd,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                timeout=timeout,
            )
        except subprocess.TimeoutExpired:
            return {"ok": False, "err": f"TIMEOUT>{timeout}s", "ms": float(timeout * 1000), "rss_mb": 0.0, "stdout_bytes": []}
        elapsed_ms = (time.perf_counter() - t0) * 1000.0
        stderr_text = proc.stderr.decode("utf-8", "replace")
        rss_mb = parse_rss_mb(stderr_text)
        if capture_jit_stats:
            jit_stats = extract_jit_stats(stderr_text)
        if proc.returncode != 0:
            err_lines = clean_error_lines(stderr_text)
            out_lines = proc.stdout.decode("utf-8", "replace").strip().splitlines()[:3]
            msg = " | ".join(err_lines[:4] if err_lines else out_lines)
            return {
                "ok": False,
                "err": f"RC={proc.returncode}: {msg}"[:240],
                "ms": elapsed_ms,
                "rss_mb": rss_mb,
                "stdout_bytes": stdout_samples + [proc.stdout],
                "jit_stats": jit_stats,
            }
        times.append(elapsed_ms)
        rsses.append(rss_mb)
        stdout_samples.append(proc.stdout)
    last = stdout_samples[-1]
    return {
        "ok": True,
        "ms": statistics.median(times),
        "rss_mb": statistics.median(rsses) if rsses else 0.0,
        "all_ms": [round(x, 2) for x in times],
        "stdout_bytes": stdout_samples,
        "stdout": last.decode("utf-8", "replace").strip(),
        "jit_stats": jit_stats,
    }


def measure_node_reference(w: dict, node_cmd: list[str]) -> dict:
    cmd, cwd = workload_command(w, node_cmd)
    try:
        proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=w["timeout"])
    except subprocess.TimeoutExpired:
        return {"ok": False, "err": f"TIMEOUT>{w['timeout']}s", "stdout_bytes": []}
    if proc.returncode != 0:
        err_lines = clean_error_lines(proc.stderr.decode("utf-8", "replace"))
        return {"ok": False, "err": f"RC={proc.returncode}: " + (" | ".join(err_lines[:4]))[:240], "stdout_bytes": [proc.stdout]}
    return {"ok": True, "stdout_bytes": [proc.stdout], "stdout": proc.stdout.decode("utf-8", "replace").strip()}


def geomean(vals: list[float]) -> float | None:
    clean = [v for v in vals if v is not None and v > 0]
    if not clean:
        return None
    return math.exp(sum(math.log(v) for v in clean) / len(clean))


def fmt_ratio(v: float | None) -> str:
    return f"{v:.2f}x" if v is not None else "—"


def fmt_ms(v: float | None) -> str:
    return f"{v:.1f}" if v is not None else "—"


def fmt_mb(v: float | None) -> str:
    return f"{v:.1f}" if v is not None else "—"


def print_startup_table(startup: dict, selected: list[str]) -> None:
    print('\n### Empty Startup (`-e ";"`)')
    print("")
    print("| Runtime | Median ms | Peak RSS MB |")
    print("| :--- | ---: | ---: |")
    for rt in selected:
        r = startup.get(rt, {})
        if r.get("ok"):
            print(f"| {rt} | {fmt_ms(r.get('ms'))} | {fmt_mb(r.get('rss_mb'))} |")
        else:
            print(f"| {rt} | FAIL | {r.get('err', 'error')} |")


def print_workload_table(rows: list[dict], selected: list[str], summary: dict) -> None:
    headers = ["Workload", "Status"]
    for rt in selected:
        headers.append(f"{rt} ms")
    headers += ["Aorta/Bun", "Aorta/Node", "JIT/noJIT"]
    for rt in selected:
        headers.append(f"{rt} RSS MB")

    print("\n### OSS Workload Results (median ms / median peak RSS)")
    print("")
    print("| " + " | ".join(headers) + " |")
    print("| :--- | :--- | " + " | ".join(["---:"] * (len(headers) - 2)) + " |")

    for row in rows:
        cells = [f"`{row['id']}`", row["status"]]
        for rt in selected:
            r = row["runtimes"].get(rt, {})
            cells.append(fmt_ms(r["ms"]) if r.get("ok") else "FAIL")
        cells.append(fmt_ratio(row["ratios"]["aorta_vs_bun"]))
        cells.append(fmt_ratio(row["ratios"]["aorta_vs_node"]))
        cells.append(fmt_ratio(row["ratios"]["jit_vs_nojit"]))
        for rt in selected:
            r = row["runtimes"].get(rt, {})
            cells.append(fmt_mb(r.get("rss_mb")) if r.get("ok") else "—")
        print("| " + " | ".join(cells) + " |")

    # Geomean row
    g = summary["geomean"]
    gcells = ["**GEOMEAN**", ""]
    for _ in selected:
        gcells.append("")
    gcells += [
        f"**{fmt_ratio(g['aorta_vs_bun'])}**",
        f"**{fmt_ratio(g['aorta_vs_node'])}**",
        f"**{fmt_ratio(g['jit_vs_nojit'])}**",
    ]
    for _ in selected:
        gcells.append("")
    print("| " + " | ".join(gcells) + " |")

    # Total row
    totals = summary["total_ms"]
    tr = summary["total_ratios"]
    tcells = ["**TOTAL**", ""]
    for rt in selected:
        tcells.append(f"**{fmt_ms(totals.get(rt))}**")
    tcells += [
        f"**{fmt_ratio(tr['aorta_vs_bun'])}**",
        f"**{fmt_ratio(tr['aorta_vs_node'])}**",
        f"**{fmt_ratio(tr['jit_vs_nojit'])}**",
    ]
    for _ in selected:
        tcells.append("")
    print("| " + " | ".join(tcells) + " |")
    print("")
    print("Ratios are speedups relative to the first-named runtime (`Aorta/Node = Node ms / Aorta ms`; `JIT/noJIT = no-JIT ms / JIT ms`). Higher is better.")


# ---------- Main ----------

def main() -> int:
    ap = argparse.ArgumentParser(description="Aorta OSS Benchmark Suite (11 workloads vs Bun/Node)")
    ap.add_argument("--setup", action="store_true", help="Install dependencies, generate fixtures, clone pinned repo, then exit")
    ap.add_argument("--setup-only", action="store_true", help="Alias for --setup")
    ap.add_argument("--runs", type=int, default=3, help="Runs per workload (median reported, default 3)")
    ap.add_argument("--tsc-runs", type=int, default=1, help="Runs for rw01 tsc workload (default 1)")
    ap.add_argument("--aorta", default=None, help=f"Path to aorta binary (default: {DEFAULT_AORTA} if present, else resolved aorta)")
    ap.add_argument("--runtimes", default="aorta,aorta_nojit,bun,node", help="Comma-separated runtimes: aorta,aorta_nojit,bun,node")
    ap.add_argument("--only", default=None, help="Comma-separated workload id/path substrings")
    ap.add_argument("--trace-jit-stats", action="store_true", help="Pass --trace-jit-stats to aorta invocations and display stats")
    ap.add_argument("--json", default=None, help="Write structured JSON results to path")
    args = ap.parse_args()

    if args.setup or args.setup_only:
        try:
            run_setup()
        except Exception as e:
            print(f"ERROR: setup failed: {e}", file=sys.stderr)
            return 1
        return 0

    selected = []
    for part in args.runtimes.split(","):
        rt = part.strip()
        if not rt:
            continue
        if rt not in RUNTIME_ORDER:
            print(f"ERROR: unknown runtime '{rt}' (valid: {', '.join(RUNTIME_ORDER)})", file=sys.stderr)
            return 2
        if rt not in selected:
            selected.append(rt)
    if not selected:
        print("ERROR: no runtimes selected", file=sys.stderr)
        return 2

    workloads = WORKLOADS
    if args.only:
        tokens = [t.strip().lower() for t in args.only.split(",") if t.strip()]
        workloads = [
            w for w in WORKLOADS
            if any(t in w["id"].lower() or t in w["file"].lower() for t in tokens)
        ]
        if not workloads:
            print(f"ERROR: --only matched no workloads: {args.only}", file=sys.stderr)
            return 2

    missing = preflight(workloads)
    if missing:
        return 1

    # Resolve binaries directly (realpaths) to avoid shim overhead.
    bins = {}
    errors = []
    for rt in selected:
        if rt in ("aorta", "aorta_nojit"):
            if "aorta" in bins:
                continue
            if args.aorta:
                p = resolve_binary("aorta", args.aorta)
            elif os.path.exists(DEFAULT_AORTA):
                p = os.path.realpath(DEFAULT_AORTA)
            else:
                p = resolve_binary("aorta")
            if p:
                bins["aorta"] = p
            else:
                errors.append("aorta binary not found (pass --aorta <path> or build target/aorta)")
        elif rt == "bun":
            p = resolve_binary("bun")
            if p:
                bins["bun"] = p
            else:
                errors.append("bun binary not found")
        elif rt == "node":
            p = resolve_binary("node")
            if p:
                bins["node"] = p
            else:
                errors.append("node binary not found")
    # Node is always needed as the stdout parity oracle.
    if "node" not in bins:
        p = resolve_binary("node")
        if p:
            bins["node"] = p
        else:
            errors.append("node binary not found (required for stdout parity baseline)")
    if errors:
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1

    node_cmd = runtime_cmd("node", bins, False)
    versions = {}
    runtime_info = {}
    for rt in selected:
        key = "aorta" if rt.startswith("aorta") else rt
        if key not in versions:
            versions[key] = get_version(key, bins[key])
        runtime_info[rt] = {"bin": bins[key], "version": versions[key]}

    sysi = get_system_info()
    print(f"Machine : {sysi['cpu']} ({sysi['cores']} cores, {sysi['ram_gb']} GB) · {sysi['os']} ({sysi['arch']})")
    for rt in selected:
        print(f"Runtime : {rt:12s} {runtime_info[rt]['version']:22s} ({runtime_info[rt]['bin']})")
    if "node" not in selected:
        print(f"Parity  : node         {versions.get('node', get_version('node', bins['node'])):22s} ({bins['node']})")
    print(f"Workloads ({len(workloads)}): {', '.join(w['id'] for w in workloads)}")

    if not HAS_USR_BIN_TIME:
        print("Warning : /usr/bin/time not found; peak RSS will be reported as 0.0 MB", file=sys.stderr)

    # Empty startup measurement (use ";" so Bun initializes JS rather than printing CLI help).
    startup_runs = max(1, args.runs)
    startup = {}
    for rt in selected:
        cmd = runtime_cmd(rt, bins, args.trace_jit_stats) + ["-e", ";"]
        r = measure(cmd, REPO_ROOT, startup_runs, timeout=30, capture_jit_stats=args.trace_jit_stats and rt.startswith("aorta"))
        startup[rt] = {
            "ok": r["ok"],
            "ms": round(r.get("ms", 0.0), 2),
            "rss_mb": round(r.get("rss_mb", 0.0), 2),
        }
        if not r["ok"]:
            startup[rt]["err"] = r.get("err", "failed")

    rows = []
    failures = []
    mismatch_errors = []

    for w in workloads:
        print(f"\n=== Running {w['id']} ===", flush=True)
        row = {
            "id": w["id"],
            "file": w["file"],
            "desc": w["desc"],
            "runtimes": {},
            "ratios": {"aorta_vs_bun": None, "aorta_vs_node": None, "jit_vs_nojit": None},
            "stdout_match": True,
            "mismatch": None,
        }
        runs = args.tsc_runs if w.get("kind") == "tsc" else args.runs
        for rt in selected:
            cmd, cwd = workload_command(w, runtime_cmd(rt, bins, args.trace_jit_stats))
            res = measure(cmd, cwd, runs, timeout=w["timeout"], capture_jit_stats=args.trace_jit_stats and rt.startswith("aorta"))
            entry = {
                "ok": res["ok"],
                "ms": round(res.get("ms", 0.0), 2),
                "rss_mb": round(res.get("rss_mb", 0.0), 2),
            }
            if res["ok"]:
                entry["all_ms"] = res.get("all_ms", [])
                entry["stdout"] = res.get("stdout", "")
                if args.trace_jit_stats and rt.startswith("aorta"):
                    entry["jit_stats"] = res.get("jit_stats", [])
            else:
                entry["err"] = res.get("err", "failed")
            row["runtimes"][rt] = entry

            if res["ok"]:
                row.setdefault("_stdout_samples", {})[rt] = list(res.get("stdout_bytes", []))
                print(f"  {rt:12s}: {entry['ms']:8.1f} ms | {entry['rss_mb']:6.1f} MB | out={entry.get('stdout', '')[:70]}", flush=True)
                if args.trace_jit_stats and rt.startswith("aorta"):
                    for line in res.get("jit_stats", []):
                        print(f"      {line}", flush=True)
            else:
                failures.append(f"{w['id']} [{rt}]: {entry['err']}")
                print(f"  {rt:12s}: FAIL ({entry['err']})", flush=True)

        # Determine Node stdout reference (run node once only if node was not in selected runtimes).
        ref_samples = None
        if "node" in row.get("_stdout_samples", {}):
            ref_samples = row["_stdout_samples"]["node"]
        elif "node" not in selected:
            ref = measure_node_reference(w, node_cmd)
            if ref["ok"]:
                ref_samples = ref["stdout_bytes"]
            else:
                failures.append(f"{w['id']} [node parity reference]: {ref.get('err', 'failed')}")
                print(f"  [!] Node parity reference failed: {ref.get('err', 'failed')}", flush=True)

        if ref_samples:
            ref_bytes = ref_samples[-1]
            mismatches = []
            for rt, samples in row.get("_stdout_samples", {}).items():
                for sample in samples:
                    if sample != ref_bytes:
                        mismatches.append((rt, ref_bytes, sample))
                        break
            if mismatches:
                row["stdout_match"] = False
                row["status"] = "MISMATCH"
                desc = "; ".join(f"{rt}: expected {exp!r}, got {got!r}" for rt, exp, got in mismatches)
                row["mismatch"] = desc[:500]
                mismatch_errors.append(f"{w['id']}: {desc[:300]}")
                print(f"  [!] STDOUT MISMATCH: {desc[:300]}", flush=True)
            else:
                row["status"] = "ok" if all(row["runtimes"].get(rt, {}).get("ok") for rt in selected) else "FAIL"
        else:
            row["stdout_match"] = False
            row["status"] = "FAIL"

        # Compute per-workload ratios only when stdout parity matched.
        rts = row["runtimes"]
        ao = rts.get("aorta", {})
        nj = rts.get("aorta_nojit", {})
        bun = rts.get("bun", {})
        node = rts.get("node", {})
        if row["stdout_match"] and ao.get("ok"):
            if bun.get("ok") and bun["ms"] > 0:
                row["ratios"]["aorta_vs_bun"] = bun["ms"] / max(ao["ms"], 0.05)
            if node.get("ok") and node["ms"] > 0:
                row["ratios"]["aorta_vs_node"] = node["ms"] / max(ao["ms"], 0.05)
            if nj.get("ok") and ao["ms"] > 0:
                row["ratios"]["jit_vs_nojit"] = nj["ms"] / max(ao["ms"], 0.05)

        # Strip internal byte samples before serialization.
        row.pop("_stdout_samples", None)
        rows.append(row)

    # Summary over valid rows (all selected runtimes succeeded and parity matched).
    valid_rows = [r for r in rows if r["status"] == "ok"]

    def collect_ratio(a: str, b: str) -> list[float]:
        vals = []
        for r in valid_rows:
            ra = r["runtimes"].get(a, {})
            rb = r["runtimes"].get(b, {})
            if ra.get("ok") and rb.get("ok") and ra["ms"] > 0 and rb["ms"] > 0:
                vals.append(rb["ms"] / max(ra["ms"], 0.05))
        return vals

    geomean_ratios = {
        "aorta_vs_bun": geomean(collect_ratio("aorta", "bun")),
        "aorta_vs_node": geomean(collect_ratio("aorta", "node")),
        "jit_vs_nojit": geomean(collect_ratio("aorta", "aorta_nojit")),
    }
    total_ms = {}
    for rt in selected:
        vals = [r["runtimes"][rt]["ms"] for r in valid_rows if r["runtimes"].get(rt, {}).get("ok")]
        total_ms[rt] = round(sum(vals), 2) if vals else None
    total_ratios = {
        "aorta_vs_bun": (total_ms.get("bun") / total_ms["aorta"]) if total_ms.get("aorta") and total_ms.get("bun") else None,
        "aorta_vs_node": (total_ms.get("node") / total_ms["aorta"]) if total_ms.get("aorta") and total_ms.get("node") else None,
        "jit_vs_nojit": (total_ms.get("aorta_nojit") / total_ms["aorta"]) if total_ms.get("aorta") and total_ms.get("aorta_nojit") else None,
    }

    startup_failures = [
        f"startup [{rt}]: {startup[rt].get('err', 'failed')}"
        for rt in selected if not startup.get(rt, {}).get("ok")
    ]
    all_failures = failures + mismatch_errors + startup_failures

    summary = {
        "geomean": {k: (round(v, 3) if v is not None else None) for k, v in geomean_ratios.items()},
        "total_ms": {rt: total_ms.get(rt) for rt in selected},
        "total_ratios": {k: (round(v, 3) if v is not None else None) for k, v in total_ratios.items()},
        "valid_workloads": len(valid_rows),
        "total_workloads": len(rows),
        "all_ok": len(all_failures) == 0,
        "failures": all_failures,
    }

    print_startup_table(startup, selected)
    print_workload_table(rows, selected, {
        "geomean": geomean_ratios,
        "total_ms": total_ms,
        "total_ratios": total_ratios,
    })

    if all_failures:
        print("\n### Failures")
        for f in all_failures:
            print(f"- {f}")

    if args.json:
        data = {
            "system": sysi,
            "runtimes": runtime_info,
            "config": {
                "runs": args.runs,
                "tsc_runs": args.tsc_runs,
                "runtimes": selected,
                "workloads": [w["id"] for w in workloads],
                "trace_jit_stats": bool(args.trace_jit_stats),
            },
            "startup": startup,
            "workloads": rows,
            "summary": summary,
        }
        json_path = os.path.abspath(args.json)
        os.makedirs(os.path.dirname(json_path), exist_ok=True)
        with open(json_path, "w", encoding="utf-8") as fp:
            json.dump(data, fp, indent=2)
        print(f"\nJSON written to {json_path}")

    if all_failures:
        print(f"\nFAILED: {len(all_failures)} failure(s)", file=sys.stderr)
        return 1
    print("\nAll selected runtimes passed with byte-for-byte stdout parity.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
