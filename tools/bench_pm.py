#!/usr/bin/env python3
"""Head-to-head benchmark harness for Aorta PM vs pnpm, bun, aube, and aubr.

Pure Python 3 stdlib only (zero external pip dependencies).
Follows the exact fixtures, flags, and measurement methodology from
aorta-pm-baseline-bench.md:
  - Small (5 pkgs): commander, minimist, ms, picocolors, semver
  - Medium (86 pkgs): chalk, dotenv, express, yargs, zod
  - Large (270 pkgs): axios, commander, eslint, express, lodash, mocha,
                      webpack, yaml, yargs, zod
  - Monorepo (2 ws pkgs, 6 ext pkgs): @probe/core + @probe/app with
                                      workspace:*, catalog:, catalogs, overrides
  - Local zero-variance HTTP/1.1 mock registry: ~100-pkg medium & ~300-pkg
    large multi-file gzip tarballs with real SHA-512 SRI integrity.

Metrics per run:
  - Wall-clock median / min / p95 (ms)
  - Peak RSS (MiB via `/usr/bin/time -l` parsing `maximum resident set size`,
    with `os.wait4()` option/fallback on non-macOS; note macOS ru_maxrss is bytes)
  - User + Sys CPU (ms)
  - `node_modules` disk usage (KB, lstat allocated blocks)
  - Mandatory `node -e "..."` verification gate so broken installs never count!

Usage:
  python3 tools/bench_pm.py --binary target/aorta
  python3 tools/bench_pm.py --binary target/aorta --tools aorta,pnpm,bun,aube \\
      --suites cold_mock,warm,noop,run,monorepo,add_rm --runs 5 \\
      --json-out bench.json --md-out bench.md
  python3 tools/bench_pm.py --self-test
"""

from __future__ import annotations

import argparse
import base64
import gzip
import hashlib
import http.server
import io
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.parse
from dataclasses import dataclass, field
from pathlib import Path


# ---------------------------------------------------------------------------
# Fixtures matching aorta-pm-baseline-bench.md verbatim
# ---------------------------------------------------------------------------

NPM_FIXTURES: dict[str, dict[str, str]] = {
    "small": {
        "commander": "^13.1.0",
        "minimist": "^1.2.8",
        "ms": "^2.1.3",
        "picocolors": "^1.1.1",
        "semver": "^7.7.1",
    },
    "medium": {
        "chalk": "^4.1.2",
        "dotenv": "^16.4.7",
        "express": "^4.21.2",
        "yargs": "^17.7.2",
        "zod": "^3.24.2",
    },
    "large": {
        "axios": "^1.7.9",
        "commander": "^13.1.0",
        "eslint": "^9.18.0",
        "express": "^4.21.2",
        "lodash": "^4.17.21",
        "mocha": "^11.1.0",
        "webpack": "^5.97.1",
        "yaml": "^2.7.0",
        "yargs": "^17.7.2",
        "zod": "^3.24.2",
    },
}

NPM_VERIFY_EXPR: dict[str, str] = {
    "small": (
        "const { Command } = require('commander');"
        "const ms = require('ms');"
        "const semver = require('semver');"
        "if (typeof Command !== 'function' || ms('1s') !== 1000 || !semver.valid('7.8.6')) process.exit(1);"
        "require('minimist'); require('picocolors');"
    ),
    "medium": (
        "require('chalk'); require('dotenv'); require('express');"
        "require('yargs'); const { z } = require('zod');"
        "if (z.string().parse('ok') !== 'ok') process.exit(1);"
    ),
    "large": (
        "require('axios'); require('commander'); require('eslint');"
        "require('express'); require('lodash'); require('mocha');"
        "require('webpack'); require('yaml'); require('yargs'); require('zod');"
    ),
    "monorepo": (
        "const app = require('./packages/app');"
        "if (!app || app.ok !== true) process.exit(1);"
    ),
}

# Baseline leaders from docs/pm-architecture.md Sec 2.1 & aorta-pm-baseline-bench.md
BASELINE_TARGETS: dict[str, dict[str, float | str]] = {
    "warm/small": {"leader": "bun", "wall_ms": 13.57, "cpu_ms": 11.01, "rss_mib": 9.20},
    "warm/medium": {"leader": "bun", "wall_ms": 30.75, "cpu_ms": 41.95, "rss_mib": 9.20},
    "warm/large": {"leader": "aube_gvs", "wall_ms": 75.43, "cpu_ms": 105.93, "rss_mib": 9.20},
    "noop/small": {"leader": "aube_local", "wall_ms": 10.35, "cpu_ms": 8.27, "rss_mib": 9.20},
    "noop/medium": {"leader": "aube_local", "wall_ms": 10.54, "cpu_ms": 9.24, "rss_mib": 9.20},
    "noop/large": {"leader": "aube_local", "wall_ms": 11.63, "cpu_ms": 11.04, "rss_mib": 9.12},
    "run/true": {"leader": "pnpm", "wall_ms": 17.10, "cpu_ms": 15.94, "rss_mib": 2.31},
    "run/node_echo": {"leader": "pnpm", "wall_ms": 49.85, "cpu_ms": 48.07, "rss_mib": 49.95},
    "monorepo/warm": {"leader": "bun", "wall_ms": 18.16, "cpu_ms": 15.81, "rss_mib": 9.14},
    "monorepo/r_run": {"leader": "pnpm", "wall_ms": 102.35, "cpu_ms": 86.47, "rss_mib": 49.16},
    "cold_npm/small": {"leader": "bun", "wall_ms": 218.32, "cpu_ms": 34.02, "rss_mib": 14.46},
    "cold_npm/medium": {"leader": "bun", "wall_ms": 607.34, "cpu_ms": 386.82, "rss_mib": 27.33},
}


# ---------------------------------------------------------------------------
# Measurement helpers (/usr/bin/time -l and os.wait4)
# ---------------------------------------------------------------------------

_TIME_REAL_RE = re.compile(r"^\s*([0-9.]+)\s+real\s+([0-9.]+)\s+user\s+([0-9.]+)\s+sys\s*$", re.MULTILINE)
_TIME_RSS_RE = re.compile(r"^\s*(\d+)\s+maximum resident set size\s*$", re.MULTILINE)
_TIME_FP_RE = re.compile(r"^\s*(\d+)\s+peak memory footprint\s*$", re.MULTILINE)


@dataclass
class Sample:
    wall_ms: float
    cpu_user_ms: float
    cpu_sys_ms: float
    rss_mib: float
    footprint_mib: float
    exit_code: int

    @property
    def cpu_total_ms(self) -> float:
        return self.cpu_user_ms + self.cpu_sys_ms


def parse_time_l(stderr_text: str) -> tuple[float, float, float, float, float]:
    """Parse macOS `/usr/bin/time -l` stderr output.

    Returns (real_ms, user_ms, sys_ms, rss_mib, footprint_mib).
    Note: on macOS, `maximum resident set size` and `peak memory footprint` are in BYTES.
    """
    m_time = _TIME_REAL_RE.search(stderr_text)
    if not m_time:
        raise ValueError(f"Could not parse real/user/sys from /usr/bin/time -l output:\n{stderr_text[-400:]}")
    real_ms = float(m_time.group(1)) * 1000.0
    user_ms = float(m_time.group(2)) * 1000.0
    sys_ms = float(m_time.group(3)) * 1000.0
    m_rss = _TIME_RSS_RE.search(stderr_text)
    rss_bytes = int(m_rss.group(1)) if m_rss else 0
    m_fp = _TIME_FP_RE.search(stderr_text)
    fp_bytes = int(m_fp.group(1)) if m_fp else 0
    mib = 1024.0 * 1024.0
    return real_ms, user_ms, sys_ms, rss_bytes / mib, fp_bytes / mib


def run_measured_cwd(
    cmd: list[str],
    cwd: Path,
    env: dict[str, str],
    timer_mode: str = "time-l",
    timeout: int = 180,
) -> tuple[Sample, str, str]:
    """Run cmd in cwd and return (Sample, stdout_text, stderr_text)."""
    use_time_l = (
        timer_mode == "time-l"
        and sys.platform == "darwin"
        and os.path.isfile("/usr/bin/time")
    )
    if use_time_l:
        t0 = time.perf_counter()
        proc = subprocess.run(
            ["/usr/bin/time", "-l", *cmd],
            cwd=str(cwd),
            env=env,
            capture_output=True,
            text=True,
            timeout=timeout,
        )
        perf_wall_ms = (time.perf_counter() - t0) * 1000.0
        try:
            _real_ms, user_ms, sys_ms, rss_mib, fp_mib = parse_time_l(proc.stderr)
            # Always use high-precision perf_counter() consistently for every sample (no 20ms clock switch!)
            wall_ms = perf_wall_ms
        except ValueError:
            wall_ms, user_ms, sys_ms, rss_mib, fp_mib = perf_wall_ms, 0.0, 0.0, 0.0, 0.0
        return Sample(wall_ms, user_ms, sys_ms, rss_mib, fp_mib, proc.returncode), proc.stdout, proc.stderr

    # os.wait4() fallback / option: microsecond wall + user + sys + ru_maxrss
    out_f = tempfile.TemporaryFile()
    err_f = tempfile.TemporaryFile()
    try:
        t0 = time.perf_counter()
        proc = subprocess.Popen(cmd, cwd=str(cwd), env=env, stdout=out_f, stderr=err_f)
        _, status, rusage = os.wait4(proc.pid, 0)
        rc = os.waitstatus_to_exitcode(status)
        wall_ms = (time.perf_counter() - t0) * 1000.0
        out_f.seek(0)
        err_f.seek(0)
        stdout = out_f.read().decode("utf-8", errors="replace")
        stderr = err_f.read().decode("utf-8", errors="replace")
        rss_div = (1024.0 * 1024.0) if sys.platform == "darwin" else 1024.0
        return Sample(
            wall_ms=wall_ms,
            cpu_user_ms=rusage.ru_utime * 1000.0,
            cpu_sys_ms=rusage.ru_stime * 1000.0,
            rss_mib=rusage.ru_maxrss / rss_div,
            footprint_mib=0.0,
            exit_code=rc,
        ), stdout, stderr
    finally:
        out_f.close()
        err_f.close()


def percentile(values: list[float], pct: float) -> float:
    if not values:
        return 0.0
    s = sorted(values)
    if len(s) == 1:
        return s[0]
    idx = (pct / 100.0) * (len(s) - 1)
    lo = int(math.floor(idx))
    hi = int(math.ceil(idx))
    if lo == hi:
        return s[lo]
    frac = idx - lo
    return s[lo] * (1.0 - frac) + s[hi] * frac


def dir_disk_usage_kb(path: Path) -> float:
    """Allocated disk usage in KiB (does NOT follow symlinks into global store)."""
    if not path.exists():
        return 0.0
    total_bytes = 0
    stack = [path]
    seen_inodes: set[tuple[int, int]] = set()
    while stack:
        cur = stack.pop()
        try:
            with os.scandir(cur) as it:
                for entry in it:
                    try:
                        st = entry.stat(follow_symlinks=False)
                        if entry.is_dir(follow_symlinks=False):
                            total_bytes += getattr(st, "st_blocks", 0) * 512
                            stack.append(Path(entry.path))
                        else:
                            key = (st.st_dev, st.st_ino)
                            if key not in seen_inodes:
                                seen_inodes.add(key)
                                blocks = getattr(st, "st_blocks", 0)
                                total_bytes += blocks * 512 if blocks else st.st_size
                    except OSError:
                        pass
        except OSError:
            pass
    return total_bytes / 1024.0


# ---------------------------------------------------------------------------
# Realistic multi-file local mock registry (100-pkg medium & 300-pkg large)
# ---------------------------------------------------------------------------

def _sha512_sri(data: bytes) -> str:
    return "sha512-" + base64.b64encode(hashlib.sha512(data).digest()).decode("ascii")


def _make_multifile_tarball(name: str, version: str, deps: dict[str, str], has_bin: bool = False) -> bytes:
    pj: dict = {"name": name, "version": version, "main": "index.js"}
    if deps:
        pj["dependencies"] = deps
    if has_bin:
        pj["bin"] = {name.split("/")[-1]: "bin/cli.js"}
    req_lines = "".join(f"require('{d}');\n" for d in sorted(deps.keys()))
    files: dict[str, tuple[bytes, int]] = {
        "package.json": (json.dumps(pj, indent=2).encode("utf-8") + b"\n", 0o644),
        "index.js": (
            (
                f"'use strict';\n{req_lines}"
                "const helper = require('./lib/helper');\n"
                "const fmt = require('./lib/format');\n"
                f"module.exports = {{ name: '{name}', version: '{version}', v: helper.compute(2) + fmt.tag().length }};\n"
            ).encode("utf-8"),
            0o644,
        ),
        "lib/helper.js": (
            (
                "'use strict';\n"
                "exports.compute = function compute(n) {\n"
                + "".join(f"  n += ({i} * 3) % 7;\n" for i in range(12))
                + "  return n;\n};\n"
            ).encode("utf-8"),
            0o644,
        ),
        "lib/format.js": (
            f"'use strict';\nexports.tag = () => '{name}@{version}';\n".encode("utf-8"),
            0o644,
        ),
        "index.d.ts": (
            "export declare const name: string;\nexport declare const version: string;\nexport declare const v: number;\n".encode("utf-8"),
            0o644,
        ),
        "README.md": (f"# {name}\n\nSynthetic benchmark fixture package v{version}.\n".encode("utf-8"), 0o644),
        "LICENSE": ("MIT License\n\nCopyright (c) 2026 Bench Fixture\n".encode("utf-8"), 0o644),
    }
    if has_bin:
        files["bin/cli.js"] = (
            f"#!/usr/bin/env node\nconsole.log('{name}@{version}');\n".encode("utf-8"),
            0o755,
        )
    tar_buf = io.BytesIO()
    with tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
        for rel in sorted(files.keys()):
            raw, mode = files[rel]
            info = tarfile.TarInfo(name=f"package/{rel}")
            info.size = len(raw)
            info.mode = mode
            info.mtime = 1700000000
            tf.addfile(info, io.BytesIO(raw))
    gz_buf = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", fileobj=gz_buf, mtime=0, compresslevel=6) as gz:
        gz.write(tar_buf.getvalue())
    return gz_buf.getvalue()


@dataclass
class BenchPkg:
    name: str
    version: str
    deps: dict[str, str]
    tarball: bytes
    sri: str
    shasum: str
    has_bin: bool


class BenchMockRegistry:
    """Zero-variance localhost HTTP/1.1 npm registry with keep-alive."""

    def __init__(self, max_pkgs: int = 300) -> None:
        self.pkgs: dict[str, BenchPkg] = {}
        self.max_pkgs = max_pkgs
        self._pack_cache: dict[tuple[str, bool], tuple[bytes, str]] = {}
        self._server: http.server.ThreadingHTTPServer | None = None
        self._thread: threading.Thread | None = None
        self.port: int = 0
        self._populate()

    @property
    def url(self) -> str:
        return f"http://127.0.0.1:{self.port}"

    def _pkg_name(self, idx: int) -> str:
        if idx % 10 == 0:
            return f"@bench/pkg-{idx:03d}"
        return f"bpkg-{idx:03d}"

    def _populate(self) -> None:
        # Build layered DAG of `max_pkgs` packages: roots are top 10 entries of each prefix
        for i in range(self.max_pkgs):
            name = self._pkg_name(i)
            deps: dict[str, str] = {}
            if i >= 1:
                deps[self._pkg_name(i - 1)] = "^1.0.0"
            if i >= 5 and i % 4 == 0:
                deps[self._pkg_name(i - 5)] = "^1.0.0"
            if i >= 11 and i % 7 == 0:
                deps[self._pkg_name(i // 2)] = "^1.0.0"
            has_bin = (i % 25 == 0)
            tb = _make_multifile_tarball(name, "1.0.0", deps, has_bin=has_bin)
            self.pkgs[name] = BenchPkg(
                name=name,
                version="1.0.0",
                deps=deps,
                tarball=tb,
                sri=_sha512_sri(tb),
                shasum=hashlib.sha1(tb).hexdigest(),
                has_bin=has_bin,
            )

    def root_deps(self, count: int) -> dict[str, str]:
        """Return root dependencies whose transitive closure is exactly `count` packages."""
        n = min(count, self.max_pkgs)
        return {self._pkg_name(n - 1): "^1.0.0"}

    def verify_expr(self, count: int) -> str:
        n = min(count, self.max_pkgs)
        root = self._pkg_name(n - 1)
        return f"const p = require('{root}'); if (p.name !== '{root}' || p.v <= 0) process.exit(1);"

    def _packument(self, name: str, abbreviated: bool) -> tuple[bytes, str] | None:
        key = (name, abbreviated)
        if key in self._pack_cache:
            return self._pack_cache[key]
        bp = self.pkgs.get(name)
        if not bp:
            return None
        base = name.split("/")[-1]
        dist = {
            "integrity": bp.sri,
            "shasum": bp.shasum,
            "tarball": f"{self.url}/{name}/-/{base}-{bp.version}.tgz",
        }
        ver_obj: dict = {"name": bp.name, "version": bp.version, "dist": dist}
        if bp.deps:
            ver_obj["dependencies"] = bp.deps
        if bp.has_bin:
            ver_obj["bin"] = {base: "bin/cli.js"}
        doc: dict = {
            "name": bp.name,
            "dist-tags": {"latest": bp.version},
            "versions": {bp.version: ver_obj},
        }
        if not abbreviated:
            doc["time"] = {
                "created": "2024-01-01T00:00:00.000Z",
                bp.version: "2024-06-01T00:00:00.000Z",
                "modified": "2024-06-01T00:00:00.000Z",
            }
        else:
            doc["modified"] = "2024-06-01T00:00:00.000Z"
        body = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        etag = f'"{hashlib.sha256(body).hexdigest()[:16]}"'
        self._pack_cache[key] = (body, etag)
        return body, etag

    def start(self) -> None:
        reg = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, format: str, *args: object) -> None:
                return

            def do_GET(self) -> None:
                path = urllib.parse.unquote(urllib.parse.urlsplit(self.path).path).lstrip("/")
                if "/-/" in path and path.endswith(".tgz"):
                    pkg_name, _ = path.split("/-/", 1)
                    bp = reg.pkgs.get(pkg_name)
                    if bp:
                        self.send_response(200)
                        self.send_header("Content-Type", "application/octet-stream")
                        self.send_header("Content-Length", str(len(bp.tarball)))
                        self.end_headers()
                        self.wfile.write(bp.tarball)
                        return
                elif path in reg.pkgs:
                    abbr = "application/vnd.npm.install-v1+json" in self.headers.get("Accept", "")
                    res = reg._packument(path, abbr)
                    if res:
                        body, etag = res
                        if self.headers.get("If-None-Match", "").strip() == etag:
                            self.send_response(304)
                            self.send_header("ETag", etag)
                            self.send_header("Content-Length", "0")
                            self.end_headers()
                            return
                        ctype = "application/vnd.npm.install-v1+json" if abbr else "application/json"
                        self.send_response(200)
                        self.send_header("Content-Type", ctype)
                        self.send_header("ETag", etag)
                        self.send_header("Content-Length", str(len(body)))
                        self.end_headers()
                        self.wfile.write(body)
                        return
                self.send_response(404)
                self.send_header("Content-Length", "2")
                self.end_headers()
                self.wfile.write(b"{}")

        self._server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self._server.server_address[1]
        self._thread = threading.Thread(target=self._server.serve_forever, daemon=True)
        self._thread.start()

    def stop(self) -> None:
        if self._server is not None:
            self._server.shutdown()
            self._server.server_close()
            self._server = None
        if self._thread is not None:
            self._thread.join(timeout=3)
            self._thread = None


# ---------------------------------------------------------------------------
# Tool definitions & binary discovery
# ---------------------------------------------------------------------------

def resolve_binary(name: str, preserve_symlink: bool = False) -> str | None:
    try:
        res = subprocess.run(["mise", "which", name], capture_output=True, text=True, timeout=5)
        if res.returncode == 0:
            p = res.stdout.strip()
            if p and os.path.isfile(p) and os.access(p, os.X_OK):
                return p if preserve_symlink else os.path.realpath(p)
    except (FileNotFoundError, subprocess.SubprocessError):
        pass
    found = shutil.which(name)
    if not found:
        return None
    return found if preserve_symlink else os.path.realpath(found)


def get_tool_version(binary: str) -> str:
    try:
        res = subprocess.run([binary, "--version"], capture_output=True, text=True, timeout=5)
        return (res.stdout.strip() or res.stderr.strip()).splitlines()[0]
    except Exception:
        return "unknown"


@dataclass
class ToolVariant:
    name: str
    family: str  # aorta, pnpm, bun, aube, aubr, bare
    binary: str
    install_args: list[str]
    frozen_args: list[str]
    run_args: list[str]
    mono_run_args: list[str]
    add_args: list[str]
    rm_args: list[str]
    pnpm_workspace_extra: str = ""
    lockfile_names: tuple[str, ...] = ("pnpm-lock.yaml",)

    def isolated_env(self, home: Path, base_path: str) -> dict[str, str]:
        return {
            "PATH": base_path,
            "HOME": str(home),
            "XDG_CACHE_HOME": str(home / ".cache"),
            "XDG_DATA_HOME": str(home / ".local" / "share"),
            "XDG_STATE_HOME": str(home / ".local" / "state"),
            "AORTA_STORE_DIR": str(home / ".aorta" / "store" / "v1"),
            "AORTA_CACHE_DIR": str(home / ".aorta" / "cache"),
            "BUN_INSTALL_CACHE_DIR": str(home / ".cache" / "bun"),
            "CI": "1",
            "NO_COLOR": "1",
        }


def build_tool_variants(aorta_bin: str | None, requested_tools: list[str]) -> list[ToolVariant]:
    expanded: list[str] = []
    group_map = {
        "aorta": ["aorta_gvs", "aorta_isolated", "aorta_hoisted"],
        "pnpm": ["pnpm", "pnpm_gvs"],
        "bun": ["bun"],
        "aube": ["aube_gvs", "aube_local", "aubr"],
    }
    for t in requested_tools:
        for item in group_map.get(t, [t]):
            if item not in expanded:
                expanded.append(item)

    pnpm_bin = resolve_binary("pnpm")
    bun_bin = resolve_binary("bun")
    aube_bin = resolve_binary("aube", preserve_symlink=True)
    aubr_bin = resolve_binary("aubr", preserve_symlink=True)

    catalog: dict[str, ToolVariant] = {}
    if aorta_bin and os.path.isfile(aorta_bin) and os.access(aorta_bin, os.X_OK):
        for vname, linker in (("aorta_gvs", "gvs"), ("aorta_isolated", "isolated"), ("aorta_hoisted", "hoisted")):
            catalog[vname] = ToolVariant(
                name=vname,
                family="aorta",
                binary=aorta_bin,
                install_args=["install", "--silent", "--node-linker", linker],
                frozen_args=["install", "--silent", "--frozen-lockfile", "--node-linker", linker],
                run_args=["run", "-s"],
                mono_run_args=["-r", "run", "-s"],
                add_args=["add", "--silent", "--node-linker", linker],
                rm_args=["remove", "--silent", "--node-linker", linker],
                lockfile_names=("pnpm-lock.yaml", "aorta.lock"),
            )
    if pnpm_bin:
        catalog["pnpm"] = ToolVariant(
            name="pnpm",
            family="pnpm",
            binary=pnpm_bin,
            install_args=["install", "--silent"],
            frozen_args=["install", "--silent", "--frozen-lockfile"],
            run_args=["run", "-s"],
            mono_run_args=["-r", "run", "-s"],
            add_args=["add", "--silent"],
            rm_args=["remove", "--silent"],
            lockfile_names=("pnpm-lock.yaml",),
        )
        catalog["pnpm_gvs"] = ToolVariant(
            name="pnpm_gvs",
            family="pnpm",
            binary=pnpm_bin,
            install_args=["install", "--silent"],
            frozen_args=["install", "--silent", "--frozen-lockfile"],
            run_args=["run", "-s"],
            mono_run_args=["-r", "run", "-s"],
            add_args=["add", "--silent"],
            rm_args=["remove", "--silent"],
            pnpm_workspace_extra="enableGlobalVirtualStore: true\n",
            lockfile_names=("pnpm-lock.yaml",),
        )
    if bun_bin:
        catalog["bun"] = ToolVariant(
            name="bun",
            family="bun",
            binary=bun_bin,
            install_args=["install", "--silent"],
            frozen_args=["install", "--silent", "--frozen-lockfile"],
            run_args=["run", "--silent"],
            mono_run_args=["run", "--workspaces", "--silent"],
            add_args=["add", "--silent"],
            rm_args=["remove", "--silent"],
            lockfile_names=("bun.lock", "bun.lockb"),
        )
    if aube_bin:
        catalog["aube_gvs"] = ToolVariant(
            name="aube_gvs",
            family="aube",
            binary=aube_bin,
            install_args=["install", "--silent", "--enable-global-virtual-store"],
            frozen_args=["install", "--silent", "--frozen-lockfile", "--enable-global-virtual-store"],
            run_args=["run", "-s"],
            mono_run_args=["-r", "run", "-s"],
            add_args=["add", "--silent", "--enable-global-virtual-store"],
            rm_args=["remove", "--silent", "--enable-global-virtual-store"],
            lockfile_names=("aube-lock.yaml", "pnpm-lock.yaml"),
        )
        catalog["aube_local"] = ToolVariant(
            name="aube_local",
            family="aube",
            binary=aube_bin,
            install_args=["install", "--silent", "--disable-global-virtual-store"],
            frozen_args=["install", "--silent", "--frozen-lockfile", "--disable-global-virtual-store"],
            run_args=["run", "-s"],
            mono_run_args=["-r", "run", "-s"],
            add_args=["add", "--silent", "--disable-global-virtual-store"],
            rm_args=["remove", "--silent", "--disable-global-virtual-store"],
            lockfile_names=("aube-lock.yaml", "pnpm-lock.yaml"),
        )
    if aubr_bin:
        catalog["aubr"] = ToolVariant(
            name="aubr",
            family="aubr",
            binary=aubr_bin,
            install_args=[],
            frozen_args=[],
            run_args=[],
            mono_run_args=[],
            add_args=[],
            rm_args=[],
            lockfile_names=(),
        )

    out: list[ToolVariant] = []
    for name in expanded:
        if name in catalog:
            out.append(catalog[name])
    return out


# ---------------------------------------------------------------------------
# Benchmark record & runner
# ---------------------------------------------------------------------------

@dataclass
class BenchResult:
    suite: str
    workload: str
    tool: str
    runs: int
    wall_median_ms: float
    wall_min_ms: float
    wall_p95_ms: float
    cpu_median_ms: float
    rss_median_mib: float
    disk_kb: float
    verified: bool
    status: str  # OK, FAILED, VERIFY_FAILED
    note: str = ""
    samples: list[dict] = field(default_factory=list)


def summarize(
    suite: str,
    workload: str,
    tool: str,
    samples: list[Sample],
    disk_kb: float,
    verified: bool,
    status: str = "OK",
    note: str = "",
) -> BenchResult:
    walls = [s.wall_ms for s in samples]
    cpus = [s.cpu_total_ms for s in samples]
    rsses = [s.rss_mib for s in samples]
    return BenchResult(
        suite=suite,
        workload=workload,
        tool=tool,
        runs=len(samples),
        wall_median_ms=statistics.median(walls) if walls else 0.0,
        wall_min_ms=min(walls) if walls else 0.0,
        wall_p95_ms=percentile(walls, 95.0),
        cpu_median_ms=statistics.median(cpus) if cpus else 0.0,
        rss_median_mib=statistics.median(rsses) if rsses else 0.0,
        disk_kb=disk_kb,
        verified=verified,
        status=status,
        note=note,
        samples=[
            {
                "wall_ms": round(s.wall_ms, 3),
                "cpu_user_ms": round(s.cpu_user_ms, 3),
                "cpu_sys_ms": round(s.cpu_sys_ms, 3),
                "rss_mib": round(s.rss_mib, 3),
                "footprint_mib": round(s.footprint_mib, 3),
                "exit_code": s.exit_code,
            }
            for s in samples
        ],
    )


def verify_node_modules(node_bin: str, expr: str, cwd: Path, env: dict[str, str]) -> tuple[bool, str]:
    res = subprocess.run([node_bin, "-e", expr], cwd=str(cwd), env=env, capture_output=True, text=True, timeout=30)
    if res.returncode == 0:
        return True, ""
    return False, (res.stderr.strip() or res.stdout.strip() or f"node exited {res.returncode}")[:200]


def write_npmrc(proj: Path, registry_url: str | None) -> None:
    if registry_url:
        (proj / ".npmrc").write_text(f"registry={registry_url}\n", encoding="utf-8")


def write_bunfig(proj: Path, registry_url: str | None) -> None:
    if registry_url:
        (proj / "bunfig.toml").write_text(f'[install]\nregistry = "{registry_url}"\n', encoding="utf-8")


def remove_node_modules(proj: Path) -> None:
    for nm in list(proj.rglob("node_modules")):
        if nm.is_dir() and not nm.is_symlink():
            shutil.rmtree(nm, ignore_errors=True)
        elif nm.is_symlink() or nm.exists():
            nm.unlink(missing_ok=True)


def setup_monorepo_fixture(proj: Path, tool: ToolVariant, registry_url: str | None = None) -> None:
    write_npmrc(proj, registry_url)
    write_bunfig(proj, registry_url)
    ws_yaml = (
        "packages:\n"
        "  - 'packages/*'\n"
        "catalog:\n"
        "  ms: ^2.1.3\n"
        "catalogs:\n"
        "  cli:\n"
        "    picocolors: ^1.1.1\n"
        "    commander: ^13.1.0\n"
        "overrides:\n"
        "  is-number: 6.0.0\n"
        + tool.pnpm_workspace_extra
    )
    (proj / "pnpm-workspace.yaml").write_text(ws_yaml, encoding="utf-8")
    (proj / "package.json").write_text(json.dumps({
        "name": "aorta-monorepo-probe",
        "private": True,
        "workspaces": {
            "packages": ["packages/*"],
            "catalog": {"ms": "^2.1.3"},
            "catalogs": {"cli": {"picocolors": "^1.1.1", "commander": "^13.1.0"}},
        },
        "overrides": {"is-number": "6.0.0"},
    }, indent=2) + "\n", encoding="utf-8")
    core = proj / "packages" / "core"
    app = proj / "packages" / "app"
    core.mkdir(parents=True)
    app.mkdir(parents=True)
    (core / "package.json").write_text(json.dumps({
        "name": "@probe/core",
        "version": "1.0.0",
        "main": "index.js",
        "dependencies": {"is-odd": "^3.0.1", "ms": "catalog:"},
        "scripts": {"ping": "node -e \"console.log('core')\""},
    }, indent=2) + "\n", encoding="utf-8")
    (core / "index.js").write_text(
        "const isOdd = require('is-odd'); const ms = require('ms');\n"
        "module.exports = { odd: isOdd(3), ms: ms('1s') };\n",
        encoding="utf-8",
    )
    (app / "package.json").write_text(json.dumps({
        "name": "@probe/app",
        "version": "1.0.0",
        "main": "index.js",
        "dependencies": {
            "@probe/core": "workspace:*",
            "commander": "catalog:cli",
            "picocolors": "catalog:cli",
            "semver": "^7.7.1",
        },
        "scripts": {"ping": "node -e \"console.log('app')\""},
    }, indent=2) + "\n", encoding="utf-8")
    (app / "index.js").write_text(
        "const core = require('@probe/core'); require('commander'); require('picocolors'); require('semver');\n"
        "module.exports = { ok: core.odd === true && core.ms === 1000 };\n",
        encoding="utf-8",
    )


def verify_gvs_active(tool: ToolVariant, proj: Path) -> tuple[bool, str]:
    """Verify GVS tools actually symlink packages to an external global virtual store."""
    if not tool.name.endswith("_gvs"):
        return True, ""
    nm = proj / "node_modules"
    if not nm.exists():
        return False, "node_modules missing"
    proj_real = os.path.realpath(str(proj))
    found_external = False
    for root_dir in (nm, proj / "packages" / "app" / "node_modules", proj / "packages" / "core" / "node_modules"):
        if not root_dir.exists():
            continue
        for entry in root_dir.iterdir():
            if entry.name.startswith("."):
                continue
            candidates = list(entry.iterdir()) if entry.name.startswith("@") and entry.is_dir() else [entry]
            for c in candidates:
                if c.is_symlink():
                    resolved = os.path.realpath(str(c))
                    if not resolved.startswith(proj_real + os.sep):
                        found_external = True
                        break
            if found_external:
                break
        if found_external:
            break
    if not found_external:
        return False, f"{tool.name} did not link packages to an external global virtual store"
    return True, ""


def clear_dir_contents(path: Path) -> None:
    if path.exists():
        shutil.rmtree(path, ignore_errors=True)
    path.mkdir(parents=True, exist_ok=True)


# ---------------------------------------------------------------------------
# Suite executors
# ---------------------------------------------------------------------------

def run_suites(
    tools: list[ToolVariant],
    suites: list[str],
    sizes: list[str],
    runs: int,
    warmup: int,
    timer_mode: str,
    node_bin: str,
    mock_reg: BenchMockRegistry | None,
    base_tmp: Path,
    verbose: bool,
) -> list[BenchResult]:
    results: list[BenchResult] = []
    base_path = os.environ.get("PATH", "/usr/bin:/bin")
    install_tools = [t for t in tools if t.family != "aubr"]

    def log(msg: str) -> None:
        print(msg, flush=True)

    # 1. cold_mock (100-pkg medium & 300-pkg large against local mock registry)
    if "cold_mock" in suites and mock_reg is not None:
        mock_sizes = [("medium_100", 100), ("large_300", 300)]
        for label, count in mock_sizes:
            if "medium" not in sizes and label.startswith("medium"):
                continue
            if "large" not in sizes and label.startswith("large"):
                continue
            deps = mock_reg.root_deps(count)
            v_expr = mock_reg.verify_expr(count)
            for tool in install_tools:
                samples: list[Sample] = []
                disk_kb = 0.0
                verified = False
                status = "OK"
                note = ""
                for r in range(runs):
                    root = Path(tempfile.mkdtemp(prefix=f"cold_mock_{tool.name}_", dir=str(base_tmp)))
                    proj = root / "proj"
                    home = root / "home"
                    proj.mkdir(parents=True)
                    home.mkdir(parents=True)
                    env = tool.isolated_env(home, base_path)
                    write_npmrc(proj, mock_reg.url)
                    write_bunfig(proj, mock_reg.url)
                    if tool.pnpm_workspace_extra:
                        (proj / "pnpm-workspace.yaml").write_text(tool.pnpm_workspace_extra, encoding="utf-8")
                    (proj / "package.json").write_text(
                        json.dumps({"name": f"bench-{label}", "version": "1.0.0", "dependencies": deps}, indent=2) + "\n",
                        encoding="utf-8",
                    )
                    s, _, err = run_measured_cwd([tool.binary, *tool.install_args], proj, env, timer_mode)
                    if s.exit_code != 0:
                        status = "FAILED"
                        note = err.strip()[:160]
                        shutil.rmtree(root, ignore_errors=True)
                        break
                    ok, v_err = verify_node_modules(node_bin, v_expr, proj, env)
                    if ok:
                        ok, v_err = verify_gvs_active(tool, proj)
                    if not ok:
                        status = "VERIFY_FAILED"
                        note = v_err
                        shutil.rmtree(root, ignore_errors=True)
                        break
                    verified = True
                    disk_kb = dir_disk_usage_kb(proj / "node_modules")
                    samples.append(s)
                    shutil.rmtree(root, ignore_errors=True)
                res = summarize("cold_mock", label, tool.name, samples, disk_kb, verified, status, note)
                results.append(res)
                log(f"  [cold_mock/{label}] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB  disk={res.disk_kb:7.0f} KB")

    # 2. cold_npm (real registry.npmjs.org, fresh store/cache per run)
    if "cold_npm" in suites:
        for sz in [s for s in ("small", "medium") if s in sizes]:
            deps = NPM_FIXTURES[sz]
            v_expr = NPM_VERIFY_EXPR[sz]
            for tool in install_tools:
                samples = []
                disk_kb = 0.0
                verified = False
                status = "OK"
                note = ""
                for _ in range(runs):
                    root = Path(tempfile.mkdtemp(prefix=f"cold_npm_{tool.name}_", dir=str(base_tmp)))
                    proj = root / "proj"
                    home = root / "home"
                    proj.mkdir(parents=True)
                    home.mkdir(parents=True)
                    env = tool.isolated_env(home, base_path)
                    if tool.pnpm_workspace_extra:
                        (proj / "pnpm-workspace.yaml").write_text(tool.pnpm_workspace_extra, encoding="utf-8")
                    (proj / "package.json").write_text(
                        json.dumps({"name": f"bench-npm-{sz}", "version": "1.0.0", "dependencies": deps}, indent=2) + "\n",
                        encoding="utf-8",
                    )
                    s, _, err = run_measured_cwd([tool.binary, *tool.install_args], proj, env, timer_mode)
                    if s.exit_code != 0:
                        status = "FAILED"
                        note = err.strip()[:160]
                        shutil.rmtree(root, ignore_errors=True)
                        break
                    ok, v_err = verify_node_modules(node_bin, v_expr, proj, env)
                    if ok:
                        ok, v_err = verify_gvs_active(tool, proj)
                    if not ok:
                        status = "VERIFY_FAILED"
                        note = v_err
                        shutil.rmtree(root, ignore_errors=True)
                        break
                    verified = True
                    disk_kb = dir_disk_usage_kb(proj / "node_modules")
                    samples.append(s)
                    shutil.rmtree(root, ignore_errors=True)
                res = summarize("cold_npm", sz, tool.name, samples, disk_kb, verified, status, note)
                results.append(res)
                log(f"  [cold_npm/{sz}] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB  disk={res.disk_kb:7.0f} KB")

    # 3 & 4. warm & noop (real npm fixtures with pre-generated lockfile + warm store)
    if "warm" in suites or "noop" in suites:
        for sz in [s for s in ("small", "medium", "large") if s in sizes]:
            deps = NPM_FIXTURES[sz]
            v_expr = NPM_VERIFY_EXPR[sz]
            for tool in install_tools:
                root = Path(tempfile.mkdtemp(prefix=f"warm_{sz}_{tool.name}_", dir=str(base_tmp)))
                proj = root / "proj"
                home = root / "home"
                proj.mkdir(parents=True)
                home.mkdir(parents=True)
                env = tool.isolated_env(home, base_path)
                if tool.pnpm_workspace_extra:
                    (proj / "pnpm-workspace.yaml").write_text(tool.pnpm_workspace_extra, encoding="utf-8")
                (proj / "package.json").write_text(
                    json.dumps({
                        "name": f"bench-{sz}",
                        "version": "1.0.0",
                        "dependencies": deps,
                        "scripts": {
                            "noop": "true",
                            "node_echo": "node -e \"console.log(1)\"",
                        },
                    }, indent=2) + "\n",
                    encoding="utf-8",
                )
                # Prime store + lockfile
                s0, _, err0 = run_measured_cwd([tool.binary, *tool.install_args], proj, env, timer_mode)
                if s0.exit_code != 0:
                    note = err0.strip()[:160]
                    if "warm" in suites:
                        results.append(summarize("warm", sz, tool.name, [], 0.0, False, "FAILED", note))
                    if "noop" in suites:
                        results.append(summarize("noop", sz, tool.name, [], 0.0, False, "FAILED", note))
                    log(f"  [warm/{sz}] {tool.name:<15s} FAILED priming: {note}")
                    shutil.rmtree(root, ignore_errors=True)
                    continue
                ok, v_err = verify_node_modules(node_bin, v_expr, proj, env)
                disk_kb = dir_disk_usage_kb(proj / "node_modules")
                if not ok:
                    if "warm" in suites:
                        results.append(summarize("warm", sz, tool.name, [], disk_kb, False, "VERIFY_FAILED", v_err))
                    if "noop" in suites:
                        results.append(summarize("noop", sz, tool.name, [], disk_kb, False, "VERIFY_FAILED", v_err))
                    log(f"  [warm/{sz}] {tool.name:<15s} VERIFY_FAILED: {v_err}")
                    shutil.rmtree(root, ignore_errors=True)
                    continue

                if "warm" in suites:
                    samples = []
                    ok_w = True
                    v_w = ""
                    warm_disk_kb = disk_kb
                    for i in range(warmup + runs):
                        remove_node_modules(proj)
                        s, _, _ = run_measured_cwd([tool.binary, *tool.frozen_args], proj, env, timer_mode)
                        if s.exit_code != 0:
                            ok_w = False
                            v_w = f"exit={s.exit_code}"
                            break
                        ok_r, err_r = verify_node_modules(node_bin, v_expr, proj, env)
                        if ok_r:
                            ok_r, err_r = verify_gvs_active(tool, proj)
                        if not ok_r:
                            ok_w = False
                            v_w = err_r
                            break
                        warm_disk_kb = dir_disk_usage_kb(proj / "node_modules")
                        if i >= warmup:
                            samples.append(s)
                    res = summarize("warm", sz, tool.name, samples, warm_disk_kb, ok_w, "OK" if ok_w and len(samples) == runs else "VERIFY_FAILED", v_w)
                    results.append(res)
                    log(f"  [warm/{sz}] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB  disk={res.disk_kb:7.0f} KB")

                if "noop" in suites:
                    samples = []
                    ok_n = True
                    v_n = ""
                    for i in range(warmup + runs):
                        s, _, _ = run_measured_cwd([tool.binary, *tool.frozen_args], proj, env, timer_mode)
                        if i >= warmup and s.exit_code == 0:
                            samples.append(s)
                    if len(samples) == runs:
                        ok_n, v_n = verify_node_modules(node_bin, v_expr, proj, env)
                    else:
                        ok_n = False
                    res = summarize("noop", sz, tool.name, samples, disk_kb, ok_n, "OK" if ok_n and len(samples) == runs else "VERIFY_FAILED", v_n)
                    results.append(res)
                    log(f"  [noop/{sz}] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB")

                shutil.rmtree(root, ignore_errors=True)

    # 5. run (true & node_echo + bare_sh & bare_node baselines)
    if "run" in suites:
        root = Path(tempfile.mkdtemp(prefix="bench_run_", dir=str(base_tmp)))
        proj = root / "proj"
        home = root / "home"
        proj.mkdir(parents=True)
        home.mkdir(parents=True)
        (proj / "package.json").write_text(json.dumps({
            "name": "bench-run",
            "version": "1.0.0",
            "scripts": {
                "noop": "true",
                "node_echo": "node -e \"console.log(1)\"",
            },
        }, indent=2) + "\n", encoding="utf-8")
        base_env = {"PATH": base_path, "HOME": str(home), "NO_COLOR": "1"}
        for wl, cmd in (
            ("true", ["/bin/sh", "-c", "true"]),
            ("node_echo", [node_bin, "-e", "console.log(1)"]),
        ):
            samples = []
            ok_b = True
            for i in range(warmup + runs):
                s, out_s, _ = run_measured_cwd(cmd, proj, base_env, timer_mode)
                if wl == "node_echo" and out_s.strip() != "1":
                    ok_b = False
                if i >= warmup and s.exit_code == 0 and ok_b:
                    samples.append(s)
            baseline_name = "bare_sh" if wl == "true" else "bare_node"
            res = summarize("run", wl, baseline_name, samples, 0.0, ok_b and len(samples) == runs, "OK" if ok_b and len(samples) == runs else "VERIFY_FAILED")
            results.append(res)
            log(f"  [run/{wl}] {baseline_name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB")

        run_tools = [t for t in tools if t.name in ("aorta_gvs", "pnpm", "bun", "aube_gvs", "aubr")]
        if not run_tools:
            run_tools = tools
        for script_wl, script_name in (("true", "noop"), ("node_echo", "node_echo")):
            for tool in run_tools:
                env = tool.isolated_env(home, base_path)
                cmd = [tool.binary, *tool.run_args, script_name]
                samples = []
                ok_r = True
                err_r = ""
                for i in range(warmup + runs):
                    s, out_s, _ = run_measured_cwd(cmd, proj, env, timer_mode)
                    if s.exit_code != 0:
                        ok_r = False
                        err_r = f"exit={s.exit_code}"
                        break
                    if script_wl == "node_echo" and out_s.strip() != "1":
                        ok_r = False
                        err_r = f"unexpected stdout={out_s.strip()!r}"
                        break
                    if i >= warmup:
                        samples.append(s)
                status = "OK" if ok_r and len(samples) == runs else "VERIFY_FAILED"
                res = summarize("run", script_wl, tool.name, samples, 0.0, status == "OK", status, err_r)
                results.append(res)
                log(f"  [run/{script_wl}] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB")
        shutil.rmtree(root, ignore_errors=True)

    # 6. monorepo (warm install + -r run ping)
    if "monorepo" in suites:
        for tool in install_tools:
            root = Path(tempfile.mkdtemp(prefix=f"mono_{tool.name}_", dir=str(base_tmp)))
            proj = root / "proj"
            home = root / "home"
            proj.mkdir(parents=True)
            home.mkdir(parents=True)
            env = tool.isolated_env(home, base_path)
            setup_monorepo_fixture(proj, tool)
            s0, _, err0 = run_measured_cwd([tool.binary, *tool.install_args], proj, env, timer_mode)
            if s0.exit_code != 0:
                results.append(summarize("monorepo", "warm", tool.name, [], 0.0, False, "FAILED", err0.strip()[:160]))
                log(f"  [monorepo/warm] {tool.name:<15s} FAILED priming: {err0.strip()[:120]}")
                shutil.rmtree(root, ignore_errors=True)
                continue
            ok, v_err = verify_node_modules(node_bin, NPM_VERIFY_EXPR["monorepo"], proj, env)
            if ok:
                ok, v_err = verify_gvs_active(tool, proj)
            disk_kb = dir_disk_usage_kb(proj / "node_modules") + dir_disk_usage_kb(proj / "packages" / "app" / "node_modules") + dir_disk_usage_kb(proj / "packages" / "core" / "node_modules")
            samples = []
            ok_m = ok
            err_m = v_err
            if ok_m:
                for i in range(warmup + runs):
                    remove_node_modules(proj)
                    s, _, _ = run_measured_cwd([tool.binary, *tool.frozen_args], proj, env, timer_mode)
                    if s.exit_code != 0:
                        ok_m = False
                        err_m = f"exit={s.exit_code}"
                        break
                    ok_i, err_i = verify_node_modules(node_bin, NPM_VERIFY_EXPR["monorepo"], proj, env)
                    if ok_i:
                        ok_i, err_i = verify_gvs_active(tool, proj)
                    if not ok_i:
                        ok_m = False
                        err_m = err_i
                        break
                    disk_kb = dir_disk_usage_kb(proj / "node_modules") + dir_disk_usage_kb(proj / "packages" / "app" / "node_modules") + dir_disk_usage_kb(proj / "packages" / "core" / "node_modules")
                    if i >= warmup:
                        samples.append(s)
            res = summarize("monorepo", "warm", tool.name, samples, disk_kb, ok_m, "OK" if ok_m and len(samples) == runs else "VERIFY_FAILED", err_m)
            results.append(res)
            log(f"  [monorepo/warm] {tool.name:<15s} {res.status:<13s} med={res.wall_median_ms:7.2f} ms  cpu={res.cpu_median_ms:7.2f} ms  rss={res.rss_median_mib:6.2f} MiB  disk={res.disk_kb:7.0f} KB")

            r_samples = []
            ok_rr = True
            err_rr = ""
            for i in range(warmup + runs):
                s, out_rr, _ = run_measured_cwd([tool.binary, *tool.mono_run_args, "ping"], proj, env, timer_mode)
                if s.exit_code != 0:
                    ok_rr = False
                    err_rr = f"exit={s.exit_code}"
                    break
                if ("core" not in out_rr) or ("app" not in out_rr):
                    ok_rr = False
                    err_rr = f"missing core/app in stdout={out_rr.strip()!r}"
                    break
                if i >= warmup:
                    r_samples.append(s)
            r_status = "OK" if ok_rr and len(r_samples) == runs else "VERIFY_FAILED"
            r_res = summarize("monorepo", "r_run", tool.name, r_samples, 0.0, r_status == "OK", r_status, err_rr)
            results.append(r_res)
            log(f"  [monorepo/r_run] {tool.name:<14s} {r_res.status:<13s} med={r_res.wall_median_ms:7.2f} ms  cpu={r_res.cpu_median_ms:7.2f} ms  rss={r_res.rss_median_mib:6.2f} MiB")
            shutil.rmtree(root, ignore_errors=True)

    # 7. add_rm (deterministic against local mock registry)
    if "add_rm" in suites and mock_reg is not None:
        base_pkg = "bpkg-005"
        target_pkg = "bpkg-012"
        for tool in install_tools:
            root = Path(tempfile.mkdtemp(prefix=f"add_rm_{tool.name}_", dir=str(base_tmp)))
            proj = root / "proj"
            home = root / "home"
            proj.mkdir(parents=True)
            home.mkdir(parents=True)
            env = tool.isolated_env(home, base_path)
            write_npmrc(proj, mock_reg.url)
            write_bunfig(proj, mock_reg.url)
            if tool.pnpm_workspace_extra:
                (proj / "pnpm-workspace.yaml").write_text(tool.pnpm_workspace_extra, encoding="utf-8")
            (proj / "package.json").write_text(
                json.dumps({"name": "bench-add-rm", "version": "1.0.0", "dependencies": {base_pkg: "^1.0.0"}}, indent=2) + "\n",
                encoding="utf-8",
            )
            s0, _, err0 = run_measured_cwd([tool.binary, *tool.install_args], proj, env, timer_mode)
            if s0.exit_code != 0:
                results.append(summarize("add_rm", "add", tool.name, [], 0.0, False, "FAILED", err0.strip()[:160]))
                results.append(summarize("add_rm", "rm", tool.name, [], 0.0, False, "FAILED", err0.strip()[:160]))
                shutil.rmtree(root, ignore_errors=True)
                continue
            add_samples: list[Sample] = []
            rm_samples: list[Sample] = []
            ok_add = True
            ok_rm = True
            err_add = ""
            err_rm = ""
            for i in range(warmup + runs):
                sa, _, _ = run_measured_cwd([tool.binary, *tool.add_args, target_pkg], proj, env, timer_mode)
                if sa.exit_code != 0:
                    ok_add = False
                    err_add = f"exit={sa.exit_code}"
                    break
                ok_v, err_v = verify_node_modules(node_bin, f"require('{target_pkg}'); require('{base_pkg}');", proj, env)
                if not ok_v:
                    ok_add = False
                    err_add = err_v
                    break
                sr, _, _ = run_measured_cwd([tool.binary, *tool.rm_args, target_pkg], proj, env, timer_mode)
                if sr.exit_code != 0:
                    ok_rm = False
                    err_rm = f"exit={sr.exit_code}"
                    break
                if (proj / "node_modules" / target_pkg).exists() or (proj / "node_modules" / target_pkg).is_symlink():
                    ok_rm = False
                    err_rm = f"stale node_modules/{target_pkg} remained after remove"
                    break
                ok_vr, err_vr = verify_node_modules(
                    node_bin,
                    f"require('{base_pkg}'); let gone = false; try {{ require('{target_pkg}'); }} catch (e) {{ gone = true; }} if (!gone) process.exit(1);",
                    proj,
                    env,
                )
                if not ok_vr:
                    ok_rm = False
                    err_rm = err_vr
                    break
                if i >= warmup:
                    add_samples.append(sa)
                    rm_samples.append(sr)
            add_res = summarize("add_rm", "add", tool.name, add_samples, 0.0, ok_add, "OK" if ok_add and len(add_samples) == runs else "VERIFY_FAILED", err_add)
            rm_res = summarize("add_rm", "rm", tool.name, rm_samples, 0.0, ok_rm, "OK" if ok_rm and len(rm_samples) == runs else "VERIFY_FAILED", err_rm)
            results.extend([add_res, rm_res])
            log(f"  [add_rm/add] {tool.name:<18s} {add_res.status:<13s} med={add_res.wall_median_ms:7.2f} ms  cpu={add_res.cpu_median_ms:7.2f} ms  rss={add_res.rss_median_mib:6.2f} MiB")
            log(f"  [add_rm/rm]  {tool.name:<18s} {rm_res.status:<13s} med={rm_res.wall_median_ms:7.2f} ms  cpu={rm_res.cpu_median_ms:7.2f} ms  rss={rm_res.rss_median_mib:6.2f} MiB")
            shutil.rmtree(root, ignore_errors=True)

    return results


# ---------------------------------------------------------------------------
# Reporting (Markdown + JSON)
# ---------------------------------------------------------------------------

def render_markdown(results: list[BenchResult], host_info: dict, tool_versions: dict[str, str]) -> str:
    lines = [
        "# Aorta PM Head-to-Head Benchmark Report",
        "",
        f"- **Date:** {host_info['date']}",
        f"- **Host:** {host_info['platform']} ({host_info['machine']}, {host_info['cpus']} CPUs)",
        f"- **Timer:** `{host_info['timer']}` | **Runs:** {host_info['runs']} (warmup {host_info['warmup']})",
        "- **Tools:** " + ", ".join(f"`{k}` ({v})" for k, v in tool_versions.items()),
        "",
    ]
    groups: dict[tuple[str, str], list[BenchResult]] = {}
    for r in results:
        groups.setdefault((r.suite, r.workload), []).append(r)

    for (suite, wl), rows in groups.items():
        key = f"{suite}/{wl}"
        tgt = BASELINE_TARGETS.get(key)
        header = f"## `{key}`"
        if tgt:
            header += f" (baseline leader: `{tgt['leader']}` — {tgt['wall_ms']} ms wall / {tgt['cpu_ms']} ms CPU / {tgt['rss_mib']} MiB RSS)"
        lines.append(header)
        lines.append("")
        lines.append("| Tool | Status | Wall Median (ms) | Min (ms) | P95 (ms) | CPU (ms) | Peak RSS (MiB) | `node_modules` (KB) |")
        lines.append("| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |")
        for r in sorted(rows, key=lambda x: (0 if x.status == "OK" else 1, x.wall_median_ms)):
            disk_str = f"{r.disk_kb:.0f}" if r.disk_kb > 0 else "—"
            lines.append(
                f"| `{r.tool}` | {r.status} | {r.wall_median_ms:.2f} | {r.wall_min_ms:.2f} | {r.wall_p95_ms:.2f} | {r.cpu_median_ms:.2f} | {r.rss_median_mib:.2f} | {disk_str} |"
            )
        lines.append("")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Self-test (no aorta binary required)
# ---------------------------------------------------------------------------

def run_self_test() -> int:
    # 1. Verify /usr/bin/time -l parser
    sample_stderr = (
        "        0.04 real         0.01 user         0.02 sys\n"
        "             9568256  maximum resident set size\n"
        "             9666992  peak memory footprint\n"
    )
    real_ms, user_ms, sys_ms, rss_mib, fp_mib = parse_time_l(sample_stderr)
    assert abs(real_ms - 40.0) < 0.01
    assert abs(user_ms - 10.0) < 0.01
    assert abs(sys_ms - 20.0) < 0.01
    assert abs(rss_mib - 9568256 / (1024 * 1024)) < 0.001
    assert abs(fp_mib - 9666992 / (1024 * 1024)) < 0.001

    # 2. Verify percentile math
    assert percentile([10.0, 20.0, 30.0, 40.0, 50.0], 95.0) == 48.0

    # 3. Verify mock registry builds 300 realistic multi-file gzip tarballs
    reg = BenchMockRegistry(max_pkgs=300)
    assert len(reg.pkgs) == 300
    assert "bpkg-099" in reg.root_deps(100)
    assert "bpkg-299" in reg.root_deps(300)
    bp = reg.pkgs["@bench/pkg-000"]
    with tarfile.open(fileobj=io.BytesIO(bp.tarball), mode="r:gz") as tf:
        names = set(tf.getnames())
    assert {"package/package.json", "package/index.js", "package/lib/helper.js", "package/bin/cli.js"}.issubset(names), names

    # 4. Verify live HTTP/1.1 start/stop
    reg.start()
    try:
        import urllib.request
        with urllib.request.urlopen(f"{reg.url}/bpkg-001", timeout=5) as resp:
            doc = json.loads(resp.read().decode("utf-8"))
            assert doc["name"] == "bpkg-001" and "time" in doc
    finally:
        reg.stop()

    print("SELF-TEST PASS: bench_pm.py parser, stats, and 300-pkg multi-file BenchMockRegistry verified")
    return 0


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Head-to-head benchmark suite for Aorta PM vs pnpm, bun, aube, and aubr (stdlib only).",
    )
    parser.add_argument("--binary", default="target/aorta", help="Path to aorta binary (default: target/aorta)")
    parser.add_argument(
        "--tools",
        default="aorta,pnpm,bun,aube",
        help="Comma-separated tools/variants (default: aorta,pnpm,bun,aube)",
    )
    parser.add_argument(
        "--suites",
        default="cold_mock,cold_npm,warm,noop,run,monorepo,add_rm",
        help="Comma-separated suites (default: cold_mock,cold_npm,warm,noop,run,monorepo,add_rm)",
    )
    parser.add_argument(
        "--sizes",
        default="small,medium,large",
        help="Comma-separated fixture sizes (default: small,medium,large)",
    )
    parser.add_argument("--runs", type=int, default=5, help="Measured runs per workload (default: 5)")
    parser.add_argument("--warmup", type=int, default=1, help="Warmup runs per workload (default: 1)")
    parser.add_argument(
        "--timer",
        choices=("auto", "time-l", "wait4"),
        default="auto",
        help="Timing backend: time-l (/usr/bin/time -l on macOS) or wait4 (default: auto)",
    )
    parser.add_argument("--json-out", default="", help="Write JSON results to this path")
    parser.add_argument("--md-out", default="", help="Write Markdown report to this path")
    parser.add_argument("--self-test", action="store_true", help="Run harness self-test without requiring aorta binary")
    parser.add_argument("--keep-temp", action="store_true", help="Keep temporary benchmark directory")
    parser.add_argument("--verbose", action="store_true", help="Verbose logging")
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    node_bin = resolve_binary("node")
    if not node_bin:
        print("error: node binary not found on PATH", file=sys.stderr)
        return 2

    timer_mode = args.timer
    if timer_mode == "auto":
        # Use os.wait4() + time.perf_counter() consistently across all platforms/tools:
        # sub-microsecond wall clock, microsecond CPU (user+sys), and exact kernel ru_maxrss
        # without /usr/bin/time -l's 10ms CPU/real quantization or mixed-clock bias.
        timer_mode = "wait4"

    aorta_bin = os.path.abspath(args.binary) if args.binary else None
    requested_tools = [t.strip() for t in args.tools.split(",") if t.strip()]
    suites = [s.strip() for s in args.suites.split(",") if s.strip()]
    sizes = [s.strip() for s in args.sizes.split(",") if s.strip()]

    tools = build_tool_variants(aorta_bin, requested_tools)
    if not tools:
        print("error: no usable tool binaries found for --tools " + args.tools, file=sys.stderr)
        return 2

    ver_cache: dict[str, str] = {}
    tool_versions: dict[str, str] = {}
    for t in tools:
        if t.binary not in ver_cache:
            ver_cache[t.binary] = get_tool_version(t.binary)
        tool_versions[t.name] = f"{ver_cache[t.binary]} ({t.binary})"

    need_mock = ("cold_mock" in suites) or ("add_rm" in suites)
    mock_reg: BenchMockRegistry | None = None
    if need_mock:
        max_pkgs = 300 if "large" in sizes else 100
        mock_reg = BenchMockRegistry(max_pkgs=max_pkgs)
        mock_reg.start()

    base_tmp = Path(tempfile.mkdtemp(prefix="aorta_pm_bench_"))
    try:
        print(f"Aorta PM Bench | tools={[t.name for t in tools]} | suites={suites} | runs={args.runs} | timer={timer_mode}")
        results = run_suites(
            tools=tools,
            suites=suites,
            sizes=sizes,
            runs=args.runs,
            warmup=args.warmup,
            timer_mode=timer_mode,
            node_bin=node_bin,
            mock_reg=mock_reg,
            base_tmp=base_tmp,
            verbose=args.verbose,
        )
    finally:
        if mock_reg is not None:
            mock_reg.stop()
        if args.keep_temp:
            print(f"kept temp dir: {base_tmp}")
        else:
            shutil.rmtree(base_tmp, ignore_errors=True)

    host_info = {
        "date": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "platform": platform.platform(),
        "machine": platform.machine(),
        "cpus": os.cpu_count() or 1,
        "timer": timer_mode,
        "runs": args.runs,
        "warmup": args.warmup,
    }

    md = render_markdown(results, host_info, tool_versions)
    if args.md_out:
        out = Path(args.md_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(md, encoding="utf-8")
        print(f"wrote markdown report: {out}")

    if args.json_out:
        out = Path(args.json_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(
            json.dumps(
                {
                    "host": host_info,
                    "tools": tool_versions,
                    "baseline_targets": BASELINE_TARGETS,
                    "results": [
                        {
                            "suite": r.suite,
                            "workload": r.workload,
                            "tool": r.tool,
                            "runs": r.runs,
                            "wall_median_ms": round(r.wall_median_ms, 3),
                            "wall_min_ms": round(r.wall_min_ms, 3),
                            "wall_p95_ms": round(r.wall_p95_ms, 3),
                            "cpu_median_ms": round(r.cpu_median_ms, 3),
                            "rss_median_mib": round(r.rss_median_mib, 3),
                            "disk_kb": round(r.disk_kb, 1),
                            "verified": r.verified,
                            "status": r.status,
                            "note": r.note,
                            "samples": r.samples,
                        }
                        for r in results
                    ],
                },
                indent=2,
            ) + "\n",
            encoding="utf-8",
        )
        print(f"wrote json report: {out}")

    if not args.md_out:
        print("\n" + md)

    failed = [r for r in results if r.status != "OK"]
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
