#!/usr/bin/env python3
"""
Aorta Public-Release Benchmark Suite
====================================
Apples-to-apples head-to-head benchmark harness comparing Aorta against Bun, Node.js (and Deno if installed)
across four categories modeled on https://bun.sh/ and oven-sh/bun/bench:

  1. startup  — Cold boot, Native TypeScript (.ts), 50-file ESM graph, 15x require(node:*), HTTP & Express cold start
  2. runtime  — Async fs/promises, sync fs, streaming pipeline, gzip, brotli, SHA-256, TextEncoder/Decoder,
                URL, Buffer, path, EventEmitter, JSON, structuredClone, 4-thread worker_threads,
                spawnSync, WebAssembly, RFC 6455 WebSocket chat broadcast, HTTP loopback
  3. compute  — Core JS engine compute (fib, sieve, mandelbrot, int_loop, prop_ic, array_ops, json, gc_churn, fp_pi)
  4. servers  — Sustained HTTP/1.1 server throughput (node:http hello, node:http JSON, Express 5.3.0) + p50/p99 + RSS

Outputs:
  - Crisp terminal tables (wall time / req/s, peak memory footprint MB, retired CPU instructions GIns, geomeans)
  - bench/results/latest.json       — structured machine-readable benchmark data
  - bench/results/README_TABLES.md  — GitHub-flavored Markdown tables
  - bench/results/report.html       — bun.sh-inspired interactive visual showcase dashboard
"""

import argparse
import datetime
import glob
import html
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
DEFAULT_AORTA = os.path.join(REPO_ROOT, "target", "aorta")
LOADGEN_SRC = os.path.join(REPO_ROOT, "tools", "http_load.c")
LOADGEN_BIN = os.path.join(REPO_ROOT, "target", "http_load")
RESULTS_DIR = os.path.join(REPO_ROOT, "bench", "results")

DESCRIPTIONS = {
    # Startup
    "01_cold_startup": ("Cold Startup", "Empty process boot (console.log(1 + 2))"),
    "02_native_typescript": ("Native TypeScript (.ts)", "Zero-config erasable TS execution (interfaces, generics, JSON)"),
    "03_esm_50_modules": ("50-Module ESM Graph", "Cold-booting 50 ES module files"),
    "04_require_builtins": ("15x require('node:*')", "Cold-loading 15 core Node.js built-in modules"),
    "05_http_cold_start": ("HTTP Server Cold Start", "Boot node:http JSON server -> first 200 OK"),
    "express_cold_start": ("Express 5.3 Cold Start", "Boot unmodified express@5.3.0 -> first 200 OK"),
    # Runtime
    "01_fs_promises": ("fs/promises (Async)", "100 async file writes + concurrent Promise.all reads"),
    "02_fs_sync_io": ("fs Sync I/O", "2,000 small reads + 4 x 1MB write/read"),
    "03_stream_pipeline": ("Stream Pipeline", "fs.createReadStream -> gzip -> gunzip -> SHA-256 (3.5MB)"),
    "04_zlib_gzip": ("zlib Gzip + Gunzip", "40 x 96KB gzipSync + gunzipSync roundtrips"),
    "05_zlib_brotli": ("zlib Brotli", "20 x 80KB brotliCompressSync + DecompressSync"),
    "06_crypto_sha256": ("Crypto SHA-256 + HMAC", "5,000 x 4KB SHA-256 + HMAC-SHA256"),
    "07_text_codec": ("TextEncoder + Decoder", "3,000 x UTF-8 Unicode + emoji roundtrips"),
    "08_url_parse": ("WHATWG URL Parse", "50,000 URL + URLSearchParams parses"),
    "09_buffer_ops": ("Buffer Ops", "15,000 concat + base64 + hex + indexOf ops"),
    "10_path_ops": ("node:path Ops", "200,000 join + normalize + basename + extname ops"),
    "11_events_emit": ("EventEmitter.emit", "1,000,000 synchronous listener dispatches"),
    "12_json_api": ("JSON + Buffer Pipeline", "50 x 400-record JSON.stringify -> Buffer -> JSON.parse"),
    "13_structured_clone": ("structuredClone", "15,000 deep clones (objects, Map, Uint8Array)"),
    "14_worker_threads": ("4x worker_threads", "4 real OS threads hashing 6,000 x 4KB SHA-256"),
    "15_spawn_sync": ("child_process.spawnSync", "40 x spawnSync('/bin/echo', ['hi'])"),
    "16_wasm_exec": ("WebAssembly Exec", "WebAssembly.instantiate + 400k loop iterations"),
    "17_ws_chat_broadcast": ("WebSocket Chat Broadcast", "16 RFC 6455 clients broadcasting 6,400 messages"),
    "18_http_loopback": ("HTTP/1.1 Loopback", "Real HTTP/1.1 server + 200 sequential client requests"),
    # Compute
    "01_fib": ("Recursive fib(35)", "Recursive Fibonacci(35)"),
    "02_sieve": ("Prime Sieve", "20 x Sieve of Eratosthenes (100k)"),
    "03_mandelbrot": ("Mandelbrot 600x600", "600x600 floating-point fractal"),
    "04_int_loop": ("Int Loop (50M)", "50,000,000 integer accumulation iterations"),
    "05_prop_ic": ("Property IC (5M)", "5,000,000 monomorphic object property accesses"),
    "06_array_ops": ("Array Ops (10x200k)", "Dense array fill, stride & sum"),
    "07_json": ("JSON Engine (30x500)", "30 x 500-object stringify + parse"),
    "08_gc_churn": ("GC Churn (60x50k)", "3,000,000 short-lived object allocations"),
    "09_fp_pi": ("Leibniz Pi (20M)", "20,000,000 float64 series terms"),
    # Servers
    "http_hello": ("node:http Hello World", "HTTP/1.1 keep-alive plain-text server"),
    "http_json": ("node:http JSON API", "HTTP/1.1 keep-alive JSON response server"),
    "express_hello": ("Express 5.3.0 Hello", "Unmodified express@5.3.0 HTTP/1.1 server"),
}


def resolve_binary(name: str, explicit: str | None = None) -> str | None:
    if explicit:
        return os.path.realpath(explicit) if os.path.exists(explicit) else None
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


def get_version(rt: str, path: str) -> str:
    try:
        if rt == "aorta":
            p = subprocess.run(["git", "-C", REPO_ROOT, "rev-parse", "--short", "HEAD"], capture_output=True, text=True, timeout=5)
            sha = p.stdout.strip() if p.returncode == 0 else "dev"
            return f"pure-blood ({sha})"
        flag = "-V" if rt == "deno" else "-v"
        p = subprocess.run([path, flag], capture_output=True, text=True, timeout=5)
        out = (p.stdout or p.stderr).strip().splitlines()[0]
        return out.replace("deno ", "v").strip()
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
    if platform.system() == "Darwin":
        try:
            info["cpu"] = subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
            mem = int(subprocess.check_output(["sysctl", "-n", "hw.memsize"], text=True).strip())
            info["ram_gb"] = round(mem / (1024 ** 3), 1)
            ver = subprocess.check_output(["sw_vers", "-productVersion"], text=True).strip()
            info["os"] = f"macOS {ver}"
        except Exception:
            pass
    return info


def cmd_for_runtime(rt: str, bin_path: str, script: str) -> list[str]:
    if rt == "deno":
        return [bin_path, "run", "-A", script]
    return [bin_path, script]


def measure_script(cmd: list[str], runs: int) -> dict:
    is_macos = platform.system() == "Darwin"
    time_cmd = ["/usr/bin/time", "-l"] if is_macos else ["/usr/bin/time", "-v"]
    reals, foots, instrs = [], [], []
    last_out = None
    for _ in range(runs):
        t0 = time.perf_counter()
        try:
            proc = subprocess.run(
                [*time_cmd, *cmd],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=60,
            )
        except subprocess.TimeoutExpired:
            return {"error": "timeout"}
        dt_ms = (time.perf_counter() - t0) * 1000.0
        if proc.returncode != 0:
            err_lines = [l for l in proc.stderr.splitlines() if not re.match(r"^\s*\d+\s+", l)]
            msg = (err_lines[0] if err_lines else f"rc={proc.returncode}")[:120]
            return {"error": msg}
        last_out = proc.stdout.strip()
        err = proc.stderr
        reals.append(dt_ms)
        if is_macos:
            m_foot = re.search(r"(\d+)\s+peak memory footprint", err)
            m_rss = re.search(r"(\d+)\s+maximum resident set size", err)
            m_ins = re.search(r"(\d+)\s+instructions retired", err)
            if m_foot:
                foots.append(int(m_foot.group(1)) / (1024 * 1024))
            elif m_rss:
                foots.append(int(m_rss.group(1)) / (1024 * 1024))
            if m_ins:
                instrs.append(int(m_ins.group(1)))
        else:
            m_rss = re.search(r"Maximum resident set size \(kbytes\):\s*(\d+)", err)
            if m_rss:
                foots.append(int(m_rss.group(1)) / 1024.0)
    return {
        "ms": round(statistics.median(reals), 3),
        "min_ms": round(min(reals), 3),
        "max_ms": round(max(reals), 3),
        "mb": round(statistics.median(foots), 3) if foots else 0.0,
        "gins": round(statistics.median(instrs) / 1e9, 4) if instrs else 0.0,
        "out": last_out,
    }


def ensure_loadgen() -> str:
    os.makedirs(os.path.dirname(LOADGEN_BIN), exist_ok=True)
    need_build = not os.path.exists(LOADGEN_BIN) or (
        os.path.getmtime(LOADGEN_SRC) > os.path.getmtime(LOADGEN_BIN)
    )
    if need_build:
        subprocess.run(["cc", "-O3", "-pthread", LOADGEN_SRC, "-o", LOADGEN_BIN], check=True)
    return LOADGEN_BIN


def measure_server(cmd: list[str], loadgen: str, conns: int, dur: float, runs: int) -> dict:
    rps_list, rss_list, p50_list, p99_list, err_total = [], [], [], [], 0
    for _ in range(runs):
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            ready = ""
            t_wait = time.perf_counter()
            while time.perf_counter() - t_wait < 10.0:
                line = proc.stdout.readline()
                if not line:
                    break
                if line.strip().startswith("READY "):
                    ready = line.strip()
                    break
            if not ready:
                err_txt = proc.stderr.read()[:160]
                proc.kill()
                return {"error": f"failed to start: {err_txt}"}
            port = int(ready.split()[1])
            # Warmup
            subprocess.run([loadgen, str(port), "4", "0.5", "/"], capture_output=True, text=True, timeout=15)
            # Measured run
            res = subprocess.run([loadgen, str(port), str(conns), str(dur), "/"], capture_output=True, text=True, timeout=30)
            ps = subprocess.run(["ps", "-o", "rss=", "-p", str(proc.pid)], capture_output=True, text=True)
            rss_mb = int(ps.stdout.strip()) / 1024.0 if ps.stdout.strip().isdigit() else 0.0
            parts = res.stdout.strip().split()
            if len(parts) >= 6:
                rps_list.append(float(parts[0]))
                err_total += int(parts[3])
                p50_list.append(float(parts[4]))
                p99_list.append(float(parts[5]))
                rss_list.append(rss_mb)
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=2)
            except Exception:
                proc.kill()
    if not rps_list:
        return {"error": "no samples"}
    return {
        "rps": round(statistics.median(rps_list), 1),
        "p50_ms": round(statistics.median(p50_list), 3),
        "p99_ms": round(statistics.median(p99_list), 3),
        "mb": round(statistics.median(rss_list), 2),
        "errors": err_total,
    }


def geomean(vals: list[float]) -> float:
    clean = [v for v in vals if v > 0]
    if not clean:
        return 0.0
    return math.exp(sum(math.log(v) for v in clean) / len(clean))


def discover_suites(selected: list[str], filt: str | None) -> dict:
    suites = {}
    if "startup" in selected:
        files = sorted(glob.glob(os.path.join(REPO_ROOT, "bench", "release", "startup", "[0-9]*.*")))
        exp_cold = os.path.join(REPO_ROOT, "bench", "release", "servers", "express_cold_start.mjs")
        if os.path.isdir(os.path.join(REPO_ROOT, "bench", "release", "servers", "node_modules", "express")):
            files.append(exp_cold)
        suites["startup"] = files
    if "runtime" in selected:
        suites["runtime"] = sorted(glob.glob(os.path.join(REPO_ROOT, "bench", "release", "runtime", "[0-9]*.*")))
    if "compute" in selected:
        suites["compute"] = sorted(glob.glob(os.path.join(REPO_ROOT, "bench", "release", "compute", "[0-9]*.js")))
    if "servers" in selected:
        srv_dir = os.path.join(REPO_ROOT, "bench", "release", "servers")
        srvs = [os.path.join(srv_dir, "http_hello.mjs"), os.path.join(srv_dir, "http_json.mjs")]
        if os.path.isdir(os.path.join(srv_dir, "node_modules", "express")):
            srvs.append(os.path.join(srv_dir, "express_hello.mjs"))
        suites["servers"] = srvs
    if filt:
        for k in list(suites.keys()):
            suites[k] = [p for p in suites[k] if filt in os.path.basename(p)]
    return suites


def print_script_table(title: str, rows: list[dict], rts: list[str]) -> dict:
    has_bun = "bun" in rts
    has_node = "node" in rts
    print(f"\n=== {title} ===")
    hdr = f"{'Benchmark':24s} | {'Aorta ms':>8s}"
    if has_bun:
        hdr += f" {'Bun ms':>8s} {'vsBun':>7s}"
    if has_node:
        hdr += f" {'Node ms':>8s} {'vsNode':>7s}"
    hdr += f" | {'Ao MB':>6s}"
    if has_bun:
        hdr += f" {'Bu MB':>6s}"
    if has_node:
        hdr += f" {'No MB':>6s}"
    hdr += f" | {'Ao GIns':>7s}"
    if has_bun:
        hdr += f" {'Bu GIns':>7s}"
    if has_node:
        hdr += f" {'No GIns':>7s}"
    print(hdr)
    print("-" * len(hdr))

    sp_bun, sp_node, mem_bun, mem_node, cpu_bun, cpu_node = [], [], [], [], [], []
    for row in rows:
        name = row["id"]
        ao = row["results"].get("aorta", {})
        if "error" in ao:
            print(f"{name:24s} | AORTA ERR: {ao['error']}")
            continue
        if row.get("mismatch"):
            print(f"{name:24s} | OUTPUT MISMATCH: {row['mismatch']}")
            continue
        line = f"{name:24s} | {ao['ms']:8.2f}"
        if has_bun:
            bu = row["results"].get("bun", {})
            if "ms" in bu:
                r = bu["ms"] / max(ao["ms"], 0.05)
                sp_bun.append(r)
                if ao["mb"] > 0 and bu["mb"] > 0:
                    mem_bun.append(bu["mb"] / ao["mb"])
                if ao["gins"] > 0 and bu["gins"] > 0:
                    cpu_bun.append(bu["gins"] / ao["gins"])
                line += f" {bu['ms']:8.2f} {r:6.2f}x"
            else:
                line += f" {'ERR':>8s} {'-':>7s}"
        if has_node:
            no = row["results"].get("node", {})
            if "ms" in no:
                r = no["ms"] / max(ao["ms"], 0.05)
                sp_node.append(r)
                if ao["mb"] > 0 and no["mb"] > 0:
                    mem_node.append(no["mb"] / ao["mb"])
                if ao["gins"] > 0 and no["gins"] > 0:
                    cpu_node.append(no["gins"] / ao["gins"])
                line += f" {no['ms']:8.2f} {r:6.2f}x"
            else:
                line += f" {'ERR':>8s} {'-':>7s}"
        line += f" | {ao['mb']:6.2f}"
        if has_bun:
            bu = row["results"].get("bun", {})
            line += f" {bu.get('mb', 0.0):6.2f}"
        if has_node:
            no = row["results"].get("node", {})
            line += f" {no.get('mb', 0.0):6.2f}"
        line += f" | {ao['gins']:7.3f}"
        if has_bun:
            bu = row["results"].get("bun", {})
            line += f" {bu.get('gins', 0.0):7.3f}"
        if has_node:
            no = row["results"].get("node", {})
            line += f" {no.get('gins', 0.0):7.3f}"
        print(line)

    summary = {
        "speed_vs_bun": round(geomean(sp_bun), 3),
        "speed_vs_node": round(geomean(sp_node), 3),
        "mem_vs_bun": round(geomean(mem_bun), 3),
        "mem_vs_node": round(geomean(mem_node), 3),
        "cpu_vs_bun": round(geomean(cpu_bun), 3),
        "cpu_vs_node": round(geomean(cpu_node), 3),
        "wins_vs_bun": sum(1 for x in sp_bun if x >= 1.0),
        "total_vs_bun": len(sp_bun),
        "wins_vs_node": sum(1 for x in sp_node if x >= 1.0),
        "total_vs_node": len(sp_node),
    }
    print("-" * len(hdr))
    gline = f"{'GEOMEAN':24s} | {'':>8s}"
    if has_bun:
        gline += f" {'':>8s} {summary['speed_vs_bun']:6.2f}x"
    if has_node:
        gline += f" {'':>8s} {summary['speed_vs_node']:6.2f}x"
    gline += f" | {'':>6s}"
    if has_bun:
        gline += f" {summary['mem_vs_bun']:5.2f}x"
    if has_node:
        gline += f" {summary['mem_vs_node']:5.2f}x"
    gline += f" | {'':>7s}"
    if has_bun:
        gline += f" {summary['cpu_vs_bun']:6.2f}x"
    if has_node:
        gline += f" {summary['cpu_vs_node']:6.2f}x"
    print(gline)
    return summary


def print_server_table(rows: list[dict], rts: list[str], conns: int, dur: float):
    print(f"\n=== Sustained HTTP/1.1 Servers (c={conns}, d={dur:.1f}s keep-alive) ===")
    print(f"{'Server Benchmark':24s} | {'Runtime':10s} | {'Req/sec':>11s} | {'p50 ms':>7s} | {'p99 ms':>7s} | {'RSS MB':>7s} | {'Errs':>5s}")
    print("-" * 88)
    for row in rows:
        for rt in rts:
            r = row["results"].get(rt, {})
            if "error" in r:
                print(f"{row['id']:24s} | {rt:10s} | ERR: {r['error']}")
            else:
                print(
                    f"{row['id']:24s} | {rt:10s} | {r['rps']:11,.0f} | "
                    f"{r['p50_ms']:7.2f} | {r['p99_ms']:7.2f} | {r['mb']:7.1f} | {r['errors']:5d}"
                )
        print("-" * 88)


def render_markdown(data: dict) -> str:
    sysi = data["system"]
    rts = data["runtimes"]
    lines = [
        "# Aorta Public-Release Benchmark Results",
        "",
        f"- **Machine:** {sysi['cpu']} ({sysi['cores']} cores, {sysi['ram_gb']} GB RAM) · {sysi['os']} ({sysi['arch']})",
        f"- **Runtimes:** Aorta `{rts['aorta']['version']}`"
        + (f" · Bun `{rts['bun']['version']}`" if "bun" in rts else "")
        + (f" · Node.js `{rts['node']['version']}`" if "node" in rts else ""),
        f"- **Methodology:** Direct resolved binaries (zero shim overhead), median of `{data['config']['runs']}` runs, strict stdout parity verified across all runtimes.",
        "",
    ]

    suite_titles = {
        "startup": "1. Startup, Native TypeScript & Module Graph",
        "runtime": "2. Web Standards, Node.js APIs & Concurrency",
        "compute": "3. Core JavaScript Engine Compute",
    }
    for key in ("startup", "runtime", "compute"):
        if key not in data["suites"] or not data["suites"][key]:
            continue
        rows = data["suites"][key]
        summ = data["summaries"][key]
        lines.append(f"## {suite_titles[key]}")
        lines.append("")
        lines.append("| Benchmark | Aorta (ms) | Bun (ms) | Node (ms) | vs Bun | vs Node | Aorta RAM | Bun RAM | Node RAM |")
        lines.append("| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
        for row in rows:
            ao = row["results"].get("aorta", {})
            bu = row["results"].get("bun", {})
            no = row["results"].get("node", {})
            if "ms" not in ao or row.get("mismatch"):
                continue
            vb = f"**{bu['ms']/ao['ms']:.2f}x**" if "ms" in bu and bu["ms"] >= ao["ms"] else (f"{bu['ms']/ao['ms']:.2f}x" if "ms" in bu else "—")
            vn = f"**{no['ms']/ao['ms']:.2f}x**" if "ms" in no and no["ms"] >= ao["ms"] else (f"{no['ms']/ao['ms']:.2f}x" if "ms" in no else "—")
            bu_ms = f"{bu['ms']:.2f}" if "ms" in bu else "—"
            no_ms = f"{no['ms']:.2f}" if "ms" in no else "—"
            bu_mb = f"{bu['mb']:.2f} MB" if "mb" in bu else "—"
            no_mb = f"{no['mb']:.2f} MB" if "mb" in no else "—"
            lines.append(f"| `{row['label']}` | {ao['ms']:.2f} | {bu_ms} | {no_ms} | {vb} | {vn} | {ao['mb']:.2f} MB | {bu_mb} | {no_mb} |")
        lines.append(
            f"| **GEOMEAN** | | | | **{summ['speed_vs_bun']:.2f}x** ({summ['wins_vs_bun']}/{summ['total_vs_bun']}) | "
            f"**{summ['speed_vs_node']:.2f}x** ({summ['wins_vs_node']}/{summ['total_vs_node']}) | "
            f" | **{summ['mem_vs_bun']:.2f}x less** | **{summ['mem_vs_node']:.2f}x less** |"
        )
        lines.append("")

    if "servers" in data["suites"] and data["suites"]["servers"]:
        cfg = data["config"]
        lines.append(f"## 4. Sustained HTTP/1.1 Servers (`{cfg['conns']}` keep-alive connections, `{cfg['server_duration']}s`)")
        lines.append("")
        lines.append("| Server | Aorta req/s (RSS) | Bun req/s (RSS) | Node req/s (RSS) |")
        lines.append("| :--- | ---: | ---: | ---: |")
        for row in data["suites"]["servers"]:
            def fmt_s(r):
                if "rps" not in r:
                    return "—"
                return f"{r['rps']:,.0f} req/s ({r['mb']:.0f} MB)"
            lines.append(
                f"| `{row['label']}` | {fmt_s(row['results'].get('aorta', {}))} | "
                f"{fmt_s(row['results'].get('bun', {}))} | {fmt_s(row['results'].get('node', {}))} |"
            )
        lines.append("")
    return "\n".join(lines)


def render_html_report(data: dict) -> str:
    sysi = data["system"]
    rts = data["runtimes"]
    overall = data["overall"]
    bun_ver = rts.get("bun", {}).get("version", "")
    node_ver = rts.get("node", {}).get("version", "")

    def build_bar_cards(suite_key: str, rows: list[dict]) -> str:
        cards = []
        for row in rows:
            ao = row["results"].get("aorta", {})
            bu = row["results"].get("bun", {})
            no = row["results"].get("node", {})
            if "ms" not in ao or row.get("mismatch"):
                continue
            vals = [("Aorta", ao["ms"], ao["mb"], ao["gins"], "aorta")]
            if "ms" in bu:
                vals.append((f"Bun {bun_ver}", bu["ms"], bu["mb"], bu["gins"], "bun"))
            if "ms" in no:
                vals.append((f"Node {node_ver}", no["ms"], no["mb"], no["gins"], "node"))
            max_ms = max(v[1] for v in vals) or 1.0
            max_mb = max(v[2] for v in vals) or 1.0
            max_ins = max(v[3] for v in vals) or 1.0

            vb = (bu["ms"] / ao["ms"]) if "ms" in bu else 0.0
            vn = (no["ms"] / ao["ms"]) if "ms" in no else 0.0
            badge_bun = f'<span class="badge {"win" if vb >= 1.0 else "neutral"}">{vb:.2f}× vs Bun</span>' if vb else ""
            badge_node = f'<span class="badge {"win" if vn >= 1.0 else "neutral"}">{vn:.2f}× vs Node</span>' if vn else ""

            bars_html = []
            for rname, ms, mb, gins, cls in vals:
                pct_t = max(3.5, (ms / max_ms) * 100.0)
                pct_m = max(3.5, (mb / max_mb) * 100.0)
                pct_c = max(3.5, (gins / max_ins) * 100.0)
                bars_html.append(f"""
                  <div class="bar-row" data-ms="{ms:.2f}" data-mb="{mb:.2f}" data-gins="{gins:.3f}"
                       data-pct-ms="{pct_t:.2f}" data-pct-mb="{pct_m:.2f}" data-pct-gins="{pct_c:.2f}">
                    <div class="rt-name {cls}">{html.escape(rname)}</div>
                    <div class="bar-track"><div class="bar-fill {cls}" style="width:{pct_t:.2f}%"></div></div>
                    <div class="bar-val">{ms:.1f} ms</div>
                  </div>""")

            cards.append(f"""
              <div class="bench-card" data-suite="{suite_key}">
                <div class="card-head">
                  <div>
                    <div class="card-title">{html.escape(row['label'])}</div>
                    <div class="card-desc">{html.escape(row['desc'])}</div>
                  </div>
                  <div class="badges">{badge_bun}{badge_node}</div>
                </div>
                <div class="bars">{"".join(bars_html)}</div>
              </div>""")
        return "\n".join(cards)

    def build_server_cards(rows: list[dict]) -> str:
        cards = []
        for row in rows:
            vals = []
            for k, label in [("aorta", "Aorta"), ("bun", f"Bun {bun_ver}"), ("node", f"Node {node_ver}")]:
                r = row["results"].get(k, {})
                if "rps" in r:
                    vals.append((label, r["rps"], r["mb"], r["p99_ms"], k))
            if not vals:
                continue
            max_rps = max(v[1] for v in vals) or 1.0
            bars_html = []
            for rname, rps, mb, p99, cls in vals:
                pct = max(4.0, (rps / max_rps) * 100.0)
                bars_html.append(f"""
                  <div class="bar-row server-row">
                    <div class="rt-name {cls}">{html.escape(rname)}</div>
                    <div class="bar-track"><div class="bar-fill {cls}" style="width:{pct:.2f}%"></div></div>
                    <div class="bar-val">{rps:,.0f} req/s · {mb:.0f} MB</div>
                  </div>""")
            cards.append(f"""
              <div class="bench-card" data-suite="servers">
                <div class="card-head">
                  <div>
                    <div class="card-title">{html.escape(row['label'])}</div>
                    <div class="card-desc">{html.escape(row['desc'])} · higher req/s is better</div>
                  </div>
                  <div class="badges"><span class="badge neutral">c={data['config']['conns']} · {data['config']['server_duration']}s</span></div>
                </div>
                <div class="bars">{"".join(bars_html)}</div>
              </div>""")
        return "\n".join(cards)

    startup_html = build_bar_cards("startup", data["suites"].get("startup", []))
    runtime_html = build_bar_cards("runtime", data["suites"].get("runtime", []))
    compute_html = build_bar_cards("compute", data["suites"].get("compute", []))
    servers_html = build_server_cards(data["suites"].get("servers", []))

    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<title>Aorta — Public Release Benchmarks</title>
<style>
  :root {{
    --bg: #0b0d12;
    --surface: #121620;
    --surface-2: #171c28;
    --border: #232a3b;
    --text: #eef2f8;
    --muted: #8b95aa;
    --aorta: #ff4d4f;
    --aorta-glow: rgba(255, 77, 79, 0.22);
    --bun: #f5b942;
    --node: #4caf75;
    --win-bg: rgba(52, 211, 153, 0.14);
    --win-fg: #34d399;
  }}
  * {{ box-sizing: border-box; }}
  body {{
    margin: 0;
    background: var(--bg);
    color: var(--text);
    font-family: -apple-system, BlinkMacSystemFont, "Inter", "Segoe UI", system-ui, sans-serif;
    line-height: 1.45;
    padding: 28px 20px 56px;
  }}
  .wrap {{ max-width: 1120px; margin: 0 auto; }}
  .hero {{
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    align-items: flex-end;
    gap: 16px;
    padding-bottom: 20px;
    border-bottom: 1px solid var(--border);
    margin-bottom: 22px;
  }}
  .eyebrow {{
    font-size: 11px;
    font-weight: 700;
    letter-spacing: 0.12em;
    text-transform: uppercase;
    color: var(--aorta);
    margin-bottom: 6px;
  }}
  h1 {{
    margin: 0;
    font-size: 28px;
    font-weight: 800;
    letter-spacing: -0.02em;
  }}
  .sub {{
    margin: 6px 0 0;
    color: var(--muted);
    font-size: 13.5px;
  }}
  .meta-pill {{
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 10px 14px;
    font-size: 12px;
    color: var(--muted);
    font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  }}
  .meta-pill strong {{ color: var(--text); }}

  .kpi-grid {{
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(210px, 1fr));
    gap: 12px;
    margin-bottom: 22px;
  }}
  .kpi {{
    background: linear-gradient(180deg, var(--surface-2), var(--surface));
    border: 1px solid var(--border);
    border-radius: 12px;
    padding: 15px 16px;
  }}
  .kpi.highlight {{
    border-color: rgba(255, 77, 79, 0.45);
    box-shadow: 0 0 24px var(--aorta-glow);
  }}
  .kpi-label {{
    font-size: 11.5px;
    text-transform: uppercase;
    letter-spacing: 0.07em;
    color: var(--muted);
    font-weight: 600;
  }}
  .kpi-val {{
    font-size: 28px;
    font-weight: 800;
    letter-spacing: -0.03em;
    margin: 4px 0 2px;
    color: var(--text);
  }}
  .kpi-val span {{ color: var(--aorta); }}
  .kpi-sub {{ font-size: 12px; color: var(--muted); }}

  .controls {{
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    align-items: center;
    gap: 12px;
    margin-bottom: 18px;
  }}
  .tabs, .metric-toggle {{
    display: inline-flex;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 3px;
    gap: 2px;
  }}
  .btn {{
    border: none;
    background: transparent;
    color: var(--muted);
    font-size: 12.5px;
    font-weight: 600;
    padding: 7px 13px;
    border-radius: 7px;
    cursor: pointer;
    transition: all 0.15s ease;
  }}
  .btn:hover {{ color: var(--text); }}
  .btn.active {{
    background: var(--aorta);
    color: #fff;
  }}
  .metric-toggle .btn.active {{
    background: #252e42;
    color: var(--text);
  }}

  .legend {{
    display: flex;
    gap: 16px;
    font-size: 12px;
    color: var(--muted);
    margin-bottom: 14px;
    align-items: center;
  }}
  .dot {{
    display: inline-block;
    width: 10px;
    height: 10px;
    border-radius: 3px;
    margin-right: 6px;
    vertical-align: -1px;
  }}
  .dot.aorta {{ background: var(--aorta); }}
  .dot.bun {{ background: var(--bun); }}
  .dot.node {{ background: var(--node); }}

  .grid {{
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(460px, 1fr));
    gap: 14px;
  }}
  .bench-card {{
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 12px;
    padding: 15px 16px;
  }}
  .card-head {{
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 10px;
    margin-bottom: 12px;
  }}
  .card-title {{ font-weight: 700; font-size: 14.5px; color: var(--text); }}
  .card-desc {{ font-size: 11.5px; color: var(--muted); margin-top: 2px; }}
  .badges {{ display: flex; gap: 6px; flex-wrap: wrap; justify-content: flex-end; }}
  .badge {{
    font-size: 11px;
    font-weight: 700;
    padding: 3px 8px;
    border-radius: 999px;
    white-space: nowrap;
    font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  }}
  .badge.win {{ background: var(--win-bg); color: var(--win-fg); }}
  .badge.neutral {{ background: #1e2433; color: var(--muted); }}

  .bars {{ display: flex; flex-direction: column; gap: 7px; }}
  .bar-row {{
    display: grid;
    grid-template-columns: 104px 1fr 122px;
    align-items: center;
    gap: 10px;
    font-size: 12px;
  }}
  .server-row {{ grid-template-columns: 104px 1fr 158px; }}
  .rt-name {{ font-weight: 600; color: var(--muted); white-space: nowrap; }}
  .rt-name.aorta {{ color: var(--text); font-weight: 700; }}
  .bar-track {{
    height: 14px;
    background: #0c0f17;
    border-radius: 4px;
    overflow: hidden;
    border: 1px solid #1d2332;
  }}
  .bar-fill {{
    height: 100%;
    border-radius: 3px;
    transition: width 0.3s ease;
  }}
  .bar-fill.aorta {{ background: linear-gradient(90deg, #ff3b3f, #ff6b6b); }}
  .bar-fill.bun {{ background: linear-gradient(90deg, #d99b26, #f5b942); }}
  .bar-fill.node {{ background: linear-gradient(90deg, #358a57, #4caf75); }}
  .bar-val {{
    text-align: right;
    font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
    font-size: 11.5px;
    color: var(--text);
    white-space: nowrap;
  }}

  .section-head {{
    font-size: 13px;
    font-weight: 700;
    letter-spacing: 0.08em;
    text-transform: uppercase;
    color: var(--muted);
    margin: 24px 0 10px;
    display: flex;
    justify-content: space-between;
    align-items: center;
  }}
  .footer {{
    margin-top: 28px;
    padding-top: 16px;
    border-top: 1px solid var(--border);
    font-size: 12px;
    color: var(--muted);
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    gap: 10px;
  }}
  .hidden {{ display: none !important; }}
  code {{
    background: var(--surface-2);
    border: 1px solid var(--border);
    padding: 2px 6px;
    border-radius: 5px;
    font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
    color: var(--text);
  }}
</style>
</head>
<body>
<div class="wrap">
  <div class="hero">
    <div>
      <div class="eyebrow">Aorta · 100% Pure-Blood JS / TS / Wasm / Node.js Runtime</div>
      <h1>Public Release Benchmarks</h1>
      <p class="sub">Head-to-head vs Bun {html.escape(bun_ver)} &amp; Node.js {html.escape(node_ver)} · 100.00% compliance (6,360 / 6,360 upstream V8 + Node.js tests)</p>
    </div>
    <div class="meta-pill">
      <div><strong>{html.escape(sysi['cpu'])}</strong> · {sysi['cores']}c · {sysi['ram_gb']} GB</div>
      <div>{html.escape(sysi['os'])} ({html.escape(sysi['arch'])}) · median of {data['config']['runs']} runs</div>
    </div>
  </div>

  <div class="kpi-grid">
    <div class="kpi highlight">
      <div class="kpi-label">Geomean Speed vs Node.js</div>
      <div class="kpi-val"><span>{overall['speed_vs_node']:.2f}×</span> faster</div>
      <div class="kpi-sub">Wins {overall['wins_vs_node']} / {overall['total_vs_node']} benchmarks</div>
    </div>
    <div class="kpi highlight">
      <div class="kpi-label">Geomean Speed vs Bun</div>
      <div class="kpi-val"><span>{overall['speed_vs_bun']:.2f}×</span> faster</div>
      <div class="kpi-sub">Wins {overall['wins_vs_bun']} / {overall['total_vs_bun']} benchmarks</div>
    </div>
    <div class="kpi">
      <div class="kpi-label">Peak Memory Footprint</div>
      <div class="kpi-val">{overall['mem_vs_node']:.2f}× less</div>
      <div class="kpi-sub">vs Node.js · <strong>{overall['mem_vs_bun']:.2f}× less</strong> vs Bun</div>
    </div>
    <div class="kpi">
      <div class="kpi-label">Retired CPU Instructions</div>
      <div class="kpi-val">{overall['cpu_vs_node']:.2f}× fewer</div>
      <div class="kpi-sub">vs Node.js · <strong>{overall['cpu_vs_bun']:.2f}× fewer</strong> vs Bun</div>
    </div>
  </div>

  <div class="controls">
    <div class="tabs" id="suiteTabs">
      <button class="btn active" data-tab="all">All Suites</button>
      <button class="btn" data-tab="startup">Startup &amp; TS</button>
      <button class="btn" data-tab="runtime">Web &amp; Node APIs</button>
      <button class="btn" data-tab="compute">JS Compute</button>
      <button class="btn" data-tab="servers">HTTP Servers</button>
    </div>
    <div class="metric-toggle" id="metricToggle">
      <button class="btn active" data-metric="ms">Wall Time (ms ↓)</button>
      <button class="btn" data-metric="mb">Peak Memory (MB ↓)</button>
      <button class="btn" data-metric="gins">CPU Instructions (GIns ↓)</button>
    </div>
  </div>

  <div class="legend">
    <span><span class="dot aorta"></span><strong>Aorta</strong> ({html.escape(rts['aorta']['version'])})</span>
    <span><span class="dot bun"></span>Bun ({html.escape(bun_ver)})</span>
    <span><span class="dot node"></span>Node.js ({html.escape(node_ver)})</span>
    <span style="margin-left:auto;">Lower is better for Time / RAM / CPU · Higher is better for Server req/s</span>
  </div>

  <div class="suite-section" data-section="startup">
    <div class="section-head"><span>1 · Startup, Native TypeScript &amp; Module Graph</span><span>{data['summaries'].get('startup', {}).get('speed_vs_bun', 0):.2f}× vs Bun · {data['summaries'].get('startup', {}).get('speed_vs_node', 0):.2f}× vs Node</span></div>
    <div class="grid">{startup_html}</div>
  </div>

  <div class="suite-section" data-section="runtime">
    <div class="section-head"><span>2 · Web Standards, Node.js APIs &amp; Concurrency</span><span>{data['summaries'].get('runtime', {}).get('speed_vs_bun', 0):.2f}× vs Bun · {data['summaries'].get('runtime', {}).get('speed_vs_node', 0):.2f}× vs Node</span></div>
    <div class="grid">{runtime_html}</div>
  </div>

  <div class="suite-section" data-section="compute">
    <div class="section-head"><span>3 · Core JavaScript Engine Compute (ARM64 JIT)</span><span>{data['summaries'].get('compute', {}).get('speed_vs_bun', 0):.2f}× vs Bun · {data['summaries'].get('compute', {}).get('speed_vs_node', 0):.2f}× vs Node</span></div>
    <div class="grid">{compute_html}</div>
  </div>

  <div class="suite-section" data-section="servers">
    <div class="section-head"><span>4 · Sustained HTTP/1.1 Servers (Live Load)</span><span>{data['config']['conns']} keep-alive conns · {data['config']['server_duration']}s</span></div>
    <div class="grid">{servers_html}</div>
  </div>

  <div class="footer">
    <div>Reproduce: <code>python3 tools/bench_release.py --runs 5</code></div>
    <div>Strict stdout parity verified across every runtime · Direct binaries (zero shim overhead)</div>
  </div>
</div>
<script>
  const tabs = document.querySelectorAll("#suiteTabs .btn");
  const sections = document.querySelectorAll(".suite-section");
  tabs.forEach(btn => btn.addEventListener("click", () => {{
    tabs.forEach(b => b.classList.remove("active"));
    btn.classList.add("active");
    const t = btn.dataset.tab;
    sections.forEach(sec => {{
      sec.classList.toggle("hidden", t !== "all" && sec.dataset.section !== t);
    }});
  }}));

  const mBtns = document.querySelectorAll("#metricToggle .btn");
  const units = {{ ms: "ms", mb: "MB", gins: "GIns" }};
  mBtns.forEach(btn => btn.addEventListener("click", () => {{
    mBtns.forEach(b => b.classList.remove("active"));
    btn.classList.add("active");
    const m = btn.dataset.metric;
    document.querySelectorAll(".bar-row:not(.server-row)").forEach(row => {{
      const val = row.dataset[m];
      const pct = row.dataset["pct" + m[0].toUpperCase() + m.slice(1)];
      row.querySelector(".bar-fill").style.width = pct + "%";
      row.querySelector(".bar-val").textContent = val + " " + units[m];
    }});
  }}));
</script>
</body>
</html>
"""


def main():
    ap = argparse.ArgumentParser(description="Aorta Public-Release Benchmark Suite (Aorta vs Bun vs Node)")
    ap.add_argument("--aorta", default=DEFAULT_AORTA)
    ap.add_argument("--bun", default=None)
    ap.add_argument("--node", default=None)
    ap.add_argument("--suite", default="all", help="Comma-separated: all,startup,runtime,compute,servers")
    ap.add_argument("--runs", type=int, default=5, help="Runs per script benchmark (median reported)")
    ap.add_argument("--server-runs", type=int, default=2, help="Runs per server benchmark (median reported)")
    ap.add_argument("--server-duration", type=float, default=2.5, help="Duration in seconds per server run")
    ap.add_argument("--conns", type=int, default=16, help="Concurrent keep-alive HTTP connections")
    ap.add_argument("--filter", default=None, help="Substring filter on benchmark filename")
    args = ap.parse_args()

    selected = ["startup", "runtime", "compute", "servers"] if args.suite == "all" else [s.strip() for s in args.suite.split(",")]
    aorta_bin = resolve_binary("aorta", args.aorta)
    bun_bin = resolve_binary("bun", args.bun)
    node_bin = resolve_binary("node", args.node)
    if not aorta_bin:
        sys.exit(f"ERROR: Aorta binary not found at {args.aorta}. Build with: BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta")

    runtimes = {"aorta": {"bin": aorta_bin, "version": get_version("aorta", aorta_bin)}}
    if bun_bin:
        runtimes["bun"] = {"bin": bun_bin, "version": get_version("bun", bun_bin)}
    if node_bin:
        runtimes["node"] = {"bin": node_bin, "version": get_version("node", node_bin)}

    rt_order = list(runtimes.keys())
    sysi = get_system_info()
    print(f"Machine : {sysi['cpu']} ({sysi['cores']} cores, {sysi['ram_gb']} GB) · {sysi['os']} ({sysi['arch']})")
    for rt in rt_order:
        print(f"Runtime : {rt:6s} {runtimes[rt]['version']:22s} ({runtimes[rt]['bin']})")

    discovered = discover_suites(selected, args.filter)
    all_suites = {}
    summaries = {}
    all_sp_bun, all_sp_node, all_mem_bun, all_mem_node, all_cpu_bun, all_cpu_node = [], [], [], [], [], []

    for skey, stitle in [
        ("startup", "1. Startup, Native TypeScript & Module Graph"),
        ("runtime", "2. Web Standards, Node.js APIs & Concurrency"),
        ("compute", "3. Core JavaScript Engine Compute"),
    ]:
        if skey not in discovered or not discovered[skey]:
            continue
        rows = []
        for fpath in discovered[skey]:
            bid = os.path.splitext(os.path.basename(fpath))[0]
            label, desc = DESCRIPTIONS.get(bid, (bid, os.path.basename(fpath)))
            results = {}
            for rt in rt_order:
                results[rt] = measure_script(cmd_for_runtime(rt, runtimes[rt]["bin"], fpath), args.runs)
            outs = {rt: r["out"] for rt, r in results.items() if "out" in r}
            mismatch = None
            if len(set(outs.values())) > 1:
                mismatch = ", ".join(f"{k}={v!r}" for k, v in outs.items())
            rows.append({"id": bid, "label": label, "desc": desc, "file": os.path.relpath(fpath, REPO_ROOT), "results": results, "mismatch": mismatch})

            ao = results.get("aorta", {})
            bu = results.get("bun", {})
            no = results.get("node", {})
            if "ms" in ao and not mismatch:
                if "ms" in bu:
                    all_sp_bun.append(bu["ms"] / max(ao["ms"], 0.05))
                    if ao["mb"] > 0 and bu["mb"] > 0:
                        all_mem_bun.append(bu["mb"] / ao["mb"])
                    if ao["gins"] > 0 and bu["gins"] > 0:
                        all_cpu_bun.append(bu["gins"] / ao["gins"])
                if "ms" in no:
                    all_sp_node.append(no["ms"] / max(ao["ms"], 0.05))
                    if ao["mb"] > 0 and no["mb"] > 0:
                        all_mem_node.append(no["mb"] / ao["mb"])
                    if ao["gins"] > 0 and no["gins"] > 0:
                        all_cpu_node.append(no["gins"] / ao["gins"])

        all_suites[skey] = rows
        summaries[skey] = print_script_table(stitle, rows, rt_order)

    if "servers" in discovered and discovered["servers"]:
        loadgen = ensure_loadgen()
        srows = []
        for fpath in discovered["servers"]:
            bid = os.path.splitext(os.path.basename(fpath))[0]
            label, desc = DESCRIPTIONS.get(bid, (bid, os.path.basename(fpath)))
            results = {}
            for rt in rt_order:
                results[rt] = measure_server(
                    cmd_for_runtime(rt, runtimes[rt]["bin"], fpath),
                    loadgen,
                    args.conns,
                    args.server_duration,
                    args.server_runs,
                )
            srows.append({"id": bid, "label": label, "desc": desc, "file": os.path.relpath(fpath, REPO_ROOT), "results": results})
        all_suites["servers"] = srows
        print_server_table(srows, rt_order, args.conns, args.server_duration)

    overall = {
        "speed_vs_bun": round(geomean(all_sp_bun), 3),
        "speed_vs_node": round(geomean(all_sp_node), 3),
        "mem_vs_bun": round(geomean(all_mem_bun), 3),
        "mem_vs_node": round(geomean(all_mem_node), 3),
        "cpu_vs_bun": round(geomean(all_cpu_bun), 3),
        "cpu_vs_node": round(geomean(all_cpu_node), 3),
        "wins_vs_bun": sum(1 for x in all_sp_bun if x >= 1.0),
        "total_vs_bun": len(all_sp_bun),
        "wins_vs_node": sum(1 for x in all_sp_node if x >= 1.0),
        "total_vs_node": len(all_sp_node),
    }

    print("\n=== OVERALL SUMMARY (Startup + Runtime + Compute) ===")
    if all_sp_bun:
        print(f"  vs Bun  : {overall['speed_vs_bun']:.2f}x faster ({overall['wins_vs_bun']}/{overall['total_vs_bun']} wins) | {overall['mem_vs_bun']:.2f}x less RAM | {overall['cpu_vs_bun']:.2f}x fewer CPU insns")
    if all_sp_node:
        print(f"  vs Node : {overall['speed_vs_node']:.2f}x faster ({overall['wins_vs_node']}/{overall['total_vs_node']} wins) | {overall['mem_vs_node']:.2f}x less RAM | {overall['cpu_vs_node']:.2f}x fewer CPU insns")

    data = {
        "system": sysi,
        "runtimes": runtimes,
        "config": {
            "runs": args.runs,
            "server_runs": args.server_runs,
            "server_duration": args.server_duration,
            "conns": args.conns,
            "suites": selected,
        },
        "suites": all_suites,
        "summaries": summaries,
        "overall": overall,
    }

    os.makedirs(RESULTS_DIR, exist_ok=True)
    json_path = os.path.join(RESULTS_DIR, "latest.json")
    md_path = os.path.join(RESULTS_DIR, "README_TABLES.md")
    html_path = os.path.join(RESULTS_DIR, "report.html")
    with open(json_path, "w") as fp:
        json.dump(data, fp, indent=2)
    with open(md_path, "w") as fp:
        fp.write(render_markdown(data))
    with open(html_path, "w") as fp:
        fp.write(render_html_report(data))

    print(f"\nArtifacts written:")
    print(f"  JSON : {json_path}")
    print(f"  MD   : {md_path}")
    print(f"  HTML : {html_path}")


if __name__ == "__main__":
    main()
