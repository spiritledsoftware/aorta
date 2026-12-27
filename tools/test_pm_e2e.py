#!/usr/bin/env python3
"""End-to-end compatibility and security test suite for Aorta PM.

Pure Python 3 stdlib only (zero external pip dependencies).
Runs a built-in deterministic HTTP/1.1 mock npm registry and exercises:
  1. Small, medium, scoped, peer, optional (os/cpu), and bin packages
  2. Node.js AND Aorta runtime checks across gvs/isolated/hoisted/shamefully-hoist
  3. Full CLI command matrix (install, add, remove, update, run, shorthand,
     exec, dlx, ls, why, outdated, prune, init, pack, verify, store, config,
     pm cache)
  4. Security policy (default-deny postinstall, opt-ins, min-release-age,
     corrupted SHA-512, zip-slip & symlink-escape tarballs, tamper verify)
  5. Drop-in pnpm parity (argv[0] symlinks, monorepo workspaces/catalogs/
     overrides/-r/-F/-C/--if-present, bidirectional pnpm-lock.yaml v9.0
     round-trip with live pnpm, multi-lockfile interop, .npmrc expansion)
  6. Optional real-npm tests (enabled by default; skip with --offline-only)

Usage:
  python3 tools/test_pm_e2e.py --binary target/aorta
  python3 tools/test_pm_e2e.py --binary target/aorta --offline-only
  python3 tools/test_pm_e2e.py --self-test
"""

from __future__ import annotations

import argparse
import base64
import gzip
import hashlib
import http.server
import io
import json
import os
import platform
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable


# ---------------------------------------------------------------------------
# Platform & binary helpers
# ---------------------------------------------------------------------------

def current_node_os() -> str:
    s = sys.platform
    if s == "darwin":
        return "darwin"
    if s.startswith("linux"):
        return "linux"
    if s in ("win32", "cygwin"):
        return "win32"
    return s


def current_node_cpu() -> str:
    m = platform.machine().lower()
    if m in ("arm64", "aarch64"):
        return "arm64"
    if m in ("x86_64", "amd64"):
        return "x64"
    if m in ("i386", "i686", "x86"):
        return "ia32"
    return m


def incompatible_os() -> str:
    return "win32" if current_node_os() != "win32" else "freebsd"


def incompatible_cpu() -> str:
    return "ia32" if current_node_cpu() != "ia32" else "arm64"


def resolve_tool_binary(name: str, preserve_symlink: bool = False) -> str | None:
    """Resolve real binary path, bypassing mise shims when possible."""
    try:
        res = subprocess.run(
            ["mise", "which", name],
            capture_output=True,
            text=True,
            timeout=5,
        )
        if res.returncode == 0:
            candidate = res.stdout.strip()
            if candidate and os.path.isfile(candidate) and os.access(candidate, os.X_OK):
                return candidate if preserve_symlink else os.path.realpath(candidate)
    except (FileNotFoundError, subprocess.SubprocessError):
        pass
    found = shutil.which(name)
    if not found:
        return None
    if preserve_symlink:
        return found
    return os.path.realpath(found)


def sha512_sri(data: bytes) -> str:
    digest = hashlib.sha512(data).digest()
    return "sha512-" + base64.b64encode(digest).decode("ascii")


def sha1_hex(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


# ---------------------------------------------------------------------------
# Deterministic tarball builders (normal + malicious)
# ---------------------------------------------------------------------------

FIXED_MTIME = 1700000000  # 2023-11-14T22:13:20Z


def build_tarball(
    files: dict[str, tuple[bytes, int]],
    symlinks: dict[str, str] | None = None,
    raw_paths: bool = False,
) -> bytes:
    """Build a deterministic gzip-compressed npm-style tarball.

    files: mapping of relpath -> (content_bytes, mode).
    If raw_paths is False, prepends 'package/' to each path.
    symlinks: optional mapping of relpath -> link_target.
    """
    tar_buf = io.BytesIO()
    with tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
        for rel_path in sorted(files.keys()):
            content, mode = files[rel_path]
            arcname = rel_path if raw_paths else f"package/{rel_path}"
            info = tarfile.TarInfo(name=arcname)
            info.size = len(content)
            info.mode = mode
            info.uid = 0
            info.gid = 0
            info.uname = "root"
            info.gname = "root"
            info.mtime = FIXED_MTIME
            tf.addfile(info, io.BytesIO(content))
        if symlinks:
            for rel_path in sorted(symlinks.keys()):
                target = symlinks[rel_path]
                arcname = rel_path if raw_paths else f"package/{rel_path}"
                info = tarfile.TarInfo(name=arcname)
                info.type = tarfile.SYMTYPE
                info.linkname = target
                info.mode = 0o777
                info.uid = 0
                info.gid = 0
                info.mtime = FIXED_MTIME
                tf.addfile(info)

    gz_buf = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", fileobj=gz_buf, mtime=0) as gz:
        gz.write(tar_buf.getvalue())
    return gz_buf.getvalue()


def make_pkg_tarball(
    pkg_json: dict,
    extra_files: dict[str, str | bytes | tuple[str | bytes, int]] | None = None,
    symlinks: dict[str, str] | None = None,
    raw_extra_files: dict[str, tuple[bytes, int]] | None = None,
) -> bytes:
    files: dict[str, tuple[bytes, int]] = {
        "package.json": (json.dumps(pkg_json, indent=2).encode("utf-8") + b"\n", 0o644),
    }
    if extra_files:
        for path, spec in extra_files.items():
            if isinstance(spec, tuple):
                data, mode = spec
            else:
                data, mode = spec, 0o644
            raw = data.encode("utf-8") if isinstance(data, str) else data
            files[path] = (raw, mode)
    if not raw_extra_files:
        return build_tarball(files, symlinks=symlinks, raw_paths=False)
    prefixed = {f"package/{k}": v for k, v in files.items()}
    prefixed.update(raw_extra_files)
    prefixed_syms = {f"package/{k}": v for k, v in (symlinks or {}).items()}
    return build_tarball(prefixed, symlinks=prefixed_syms, raw_paths=True)


# ---------------------------------------------------------------------------
# Local deterministic HTTP/1.1 mock npm registry
# ---------------------------------------------------------------------------

@dataclass
class MockPkgVersion:
    name: str
    version: str
    pkg_json: dict
    tarball: bytes
    published_iso: str = "2024-06-01T00:00:00.000Z"
    override_integrity: str | None = None
    registry_prefix: str = ""  # "" for main registry, "/scoped" for scoped registry

    @property
    def integrity(self) -> str:
        return self.override_integrity if self.override_integrity is not None else sha512_sri(self.tarball)

    @property
    def shasum(self) -> str:
        return sha1_hex(self.tarball)


@dataclass
class MockRequestRecord:
    method: str
    path: str
    accept: str
    authorization: str
    if_none_match: str
    status: int


class MockRegistry:
    """Thread-safe deterministic HTTP/1.1 mock npm registry."""

    def __init__(self, required_auth_token: str | None = None) -> None:
        self.packages: dict[str, dict[str, MockPkgVersion]] = {}
        self.dist_tags: dict[str, dict[str, str]] = {}
        self.required_auth_token = required_auth_token
        self.requests: list[MockRequestRecord] = []
        self._lock = threading.Lock()
        self._server: http.server.ThreadingHTTPServer | None = None
        self._thread: threading.Thread | None = None
        self.port: int = 0

    @property
    def url(self) -> str:
        return f"http://127.0.0.1:{self.port}"

    @property
    def scoped_url(self) -> str:
        return f"http://127.0.0.1:{self.port}/scoped"

    @property
    def auth_url(self) -> str:
        return f"http://127.0.0.1:{self.port}/authed"

    def add_version(self, pv: MockPkgVersion, tag: str | None = "latest") -> None:
        self.packages.setdefault(pv.name, {})[pv.version] = pv
        if tag:
            self.dist_tags.setdefault(pv.name, {})[tag] = pv.version

    def _tarball_path(self, pv: MockPkgVersion) -> str:
        base = pv.name.split("/")[-1]
        return f"{pv.registry_prefix}/{pv.name}/-/{base}-{pv.version}.tgz"

    def _build_packument(self, name: str, base_url: str, abbreviated: bool, prefix: str) -> tuple[bytes, str] | None:
        vers = self.packages.get(name)
        if not vers:
            return None
        tags = self.dist_tags.get(name, {})
        if "latest" not in tags:
            tags = dict(tags)
            tags["latest"] = sorted(vers.keys())[-1]
        versions_obj: dict[str, dict] = {}
        time_obj: dict[str, str] = {"created": "2023-01-01T00:00:00.000Z"}
        latest_modified = "2023-01-01T00:00:00.000Z"
        for ver, pv in sorted(vers.items()):
            tarball_url = f"{base_url}{self._tarball_path(pv)}"
            dist = {
                "integrity": pv.integrity,
                "shasum": pv.shasum,
                "tarball": tarball_url,
            }
            if abbreviated:
                entry = {
                    "name": pv.name,
                    "version": pv.version,
                    "dist": dist,
                }
                for key in (
                    "dependencies",
                    "optionalDependencies",
                    "peerDependencies",
                    "peerDependenciesMeta",
                    "devDependencies",
                    "bundleDependencies",
                    "bundledDependencies",
                    "bin",
                    "engines",
                    "os",
                    "cpu",
                    "deprecated",
                    "hasShrinkwrap",
                    "scripts",
                ):
                    if key in pv.pkg_json:
                        if key == "scripts":
                            entry["hasInstallScript"] = any(
                                s in pv.pkg_json["scripts"]
                                for s in ("preinstall", "install", "postinstall", "prepare")
                            )
                        else:
                            entry[key] = pv.pkg_json[key]
            else:
                entry = dict(pv.pkg_json)
                entry["name"] = pv.name
                entry["version"] = pv.version
                entry["dist"] = dist
            versions_obj[ver] = entry
            time_obj[ver] = pv.published_iso
            if pv.published_iso > latest_modified:
                latest_modified = pv.published_iso
        time_obj["modified"] = latest_modified
        doc: dict = {
            "name": name,
            "dist-tags": tags,
            "versions": versions_obj,
        }
        if not abbreviated:
            doc["time"] = time_obj
        else:
            doc["modified"] = latest_modified
        body = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        etag = f'"{hashlib.sha256(body).hexdigest()[:16]}"'
        return body, etag

    def clear_requests(self) -> None:
        with self._lock:
            self.requests.clear()

    def get_requests(self) -> list[MockRequestRecord]:
        with self._lock:
            return list(self.requests)

    def _record(self, rec: MockRequestRecord) -> None:
        with self._lock:
            self.requests.append(rec)

    def start(self) -> None:
        registry = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, format: str, *args: object) -> None:
                return  # keep test output clean

            def _send_bytes(self, status: int, body: bytes, content_type: str, extra_headers: dict[str, str] | None = None) -> None:
                self.send_response(status)
                self.send_header("Content-Type", content_type)
                self.send_header("Content-Length", str(len(body)))
                if extra_headers:
                    for k, v in extra_headers.items():
                        self.send_header(k, v)
                if self.headers.get("Connection", "").lower() == "close":
                    self.send_header("Connection", "close")
                    self.close_connection = True
                self.end_headers()
                if self.command != "HEAD" and body:
                    self.wfile.write(body)

            def _send_json(self, status: int, obj: dict) -> None:
                self._send_bytes(status, json.dumps(obj).encode("utf-8"), "application/json")

            def do_GET(self) -> None:
                parsed = urllib.parse.urlsplit(self.path)
                raw_path = parsed.path
                accept = self.headers.get("Accept", "")
                auth = self.headers.get("Authorization", "")
                inm = self.headers.get("If-None-Match", "")
                prefix = ""
                sub_path = raw_path
                if raw_path.startswith("/authed/"):
                    prefix = "/authed"
                    sub_path = raw_path[len("/authed"):]
                    expected = f"Bearer {registry.required_auth_token}" if registry.required_auth_token else ""
                    if expected and auth != expected:
                        registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 401))
                        self._send_json(401, {"error": "Unauthorized"})
                        return
                elif raw_path.startswith("/scoped/"):
                    prefix = "/scoped"
                    sub_path = raw_path[len("/scoped"):]

                decoded = urllib.parse.unquote(sub_path).lstrip("/")

                if decoded == "__health":
                    registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 200))
                    self._send_json(200, {"ok": True, "packages": len(registry.packages)})
                    return

                # Tarball route: <pkg>/-/<file>.tgz
                if "/-/" in decoded and decoded.endswith(".tgz"):
                    pkg_name, fname = decoded.split("/-/", 1)
                    vers = registry.packages.get(pkg_name)
                    base = pkg_name.split("/")[-1]
                    if vers:
                        for ver, pv in vers.items():
                            if fname == f"{base}-{ver}.tgz":
                                registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 200))
                                self._send_bytes(200, pv.tarball, "application/octet-stream")
                                return
                    registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 404))
                    self._send_json(404, {"error": "Not found"})
                    return

                # Packument route: <pkg>
                if decoded in registry.packages:
                    abbreviated = "application/vnd.npm.install-v1+json" in accept
                    res = registry._build_packument(decoded, registry.url, abbreviated, prefix)
                    if res is None:
                        registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 404))
                        self._send_json(404, {"error": "Not found"})
                        return
                    body, etag = res
                    if inm and inm.strip() == etag:
                        registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 304))
                        self.send_response(304)
                        self.send_header("ETag", etag)
                        self.send_header("Content-Length", "0")
                        self.end_headers()
                        return
                    ctype = "application/vnd.npm.install-v1+json" if abbreviated else "application/json"
                    registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 200))
                    self._send_bytes(200, body, ctype, {"ETag": etag})
                    return

                registry._record(MockRequestRecord("GET", raw_path, accept, auth, inm, 404))
                self._send_json(404, {"error": f"Package {decoded} not found"})

            def do_HEAD(self) -> None:
                self.do_GET()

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


def iso_days_ago(days: int) -> str:
    ts = time.time() - days * 86400
    return time.strftime("%Y-%m-%dT%H:%M:%S.000Z", time.gmtime(ts))


def populate_standard_mock_registry(reg: MockRegistry) -> None:
    """Populate deterministic fixtures covering every E2E scenario."""
    # Core tiny leaf packages
    reg.add_version(MockPkgVersion(
        name="leaf-a",
        version="1.0.0",
        pkg_json={"name": "leaf-a", "version": "1.0.0", "main": "index.js"},
        tarball=make_pkg_tarball(
            {"name": "leaf-a", "version": "1.0.0", "main": "index.js"},
            {"index.js": "module.exports = { name: 'leaf-a', version: '1.0.0', val: 40 };\n"},
        ),
        published_iso=iso_days_ago(120),
    ))
    reg.add_version(MockPkgVersion(
        name="leaf-a",
        version="1.2.0",
        pkg_json={"name": "leaf-a", "version": "1.2.0", "main": "index.js"},
        tarball=make_pkg_tarball(
            {"name": "leaf-a", "version": "1.2.0", "main": "index.js"},
            {"index.js": "module.exports = { name: 'leaf-a', version: '1.2.0', val: 42 };\n"},
        ),
        published_iso=iso_days_ago(45),
    ))
    reg.add_version(MockPkgVersion(
        name="leaf-b",
        version="2.0.0",
        pkg_json={"name": "leaf-b", "version": "2.0.0", "main": "index.js"},
        tarball=make_pkg_tarball(
            {"name": "leaf-b", "version": "2.0.0", "main": "index.js"},
            {"index.js": "module.exports = (n) => n * 2;\n"},
        ),
        published_iso=iso_days_ago(90),
    ))
    # Transitive chain: mid-pkg -> leaf-a@^1.0.0, leaf-b@^2.0.0
    mid_json = {
        "name": "mid-pkg",
        "version": "1.0.0",
        "main": "index.js",
        "dependencies": {"leaf-a": "^1.0.0", "leaf-b": "^2.0.0"},
    }
    reg.add_version(MockPkgVersion(
        name="mid-pkg",
        version="1.0.0",
        pkg_json=mid_json,
        tarball=make_pkg_tarball(
            mid_json,
            {"index.js": "const a = require('leaf-a'); const b = require('leaf-b'); module.exports = { sum: a.val + b(1), aVer: a.version };\n"},
        ),
        published_iso=iso_days_ago(60),
    ))
    # Outdated-test package: 1.0.0 (safe old) & 1.1.0 (safe old) & 2.0.0 (safe latest major)
    for ver, days in (("1.0.0", 200), ("1.1.0", 80), ("2.0.0", 30)):
        pj = {"name": "updatable-pkg", "version": ver, "main": "index.js"}
        reg.add_version(MockPkgVersion(
            name="updatable-pkg",
            version=ver,
            pkg_json=pj,
            tarball=make_pkg_tarball(pj, {"index.js": f"module.exports = '{ver}';\n"}),
            published_iso=iso_days_ago(days),
        ))
    # Release-age cooldown package: 1.0.0 published 40 days ago, 1.1.0 published 1 day ago
    for ver, days in (("1.0.0", 40), ("1.1.0", 1)):
        pj = {"name": "cooldown-pkg", "version": ver, "main": "index.js"}
        reg.add_version(MockPkgVersion(
            name="cooldown-pkg",
            version=ver,
            pkg_json=pj,
            tarball=make_pkg_tarball(pj, {"index.js": f"module.exports = '{ver}';\n"}),
            published_iso=iso_days_ago(days),
        ))
    # Scoped package (also serves under /scoped prefix for @scope:registry tests)
    scoped_json = {"name": "@acme/greeter", "version": "1.0.0", "main": "index.js", "type": "commonjs"}
    reg.add_version(MockPkgVersion(
        name="@acme/greeter",
        version="1.0.0",
        pkg_json=scoped_json,
        tarball=make_pkg_tarball(
            scoped_json,
            {"index.js": "module.exports = (who) => 'hello ' + who;\n"},
        ),
        published_iso=iso_days_ago(50),
    ))
    scoped_alt_json = {"name": "@private/secret-lib", "version": "1.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="@private/secret-lib",
        version="1.0.0",
        pkg_json=scoped_alt_json,
        tarball=make_pkg_tarball(
            scoped_alt_json,
            {"index.js": "module.exports = 'from-private-registry';\n"},
        ),
        published_iso=iso_days_ago(50),
        registry_prefix="/scoped",
    ))
    # Authed package
    auth_json = {"name": "@authed/token-pkg", "version": "1.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="@authed/token-pkg",
        version="1.0.0",
        pkg_json=auth_json,
        tarball=make_pkg_tarball(
            auth_json,
            {"index.js": "module.exports = 'authed-ok';\n"},
        ),
        published_iso=iso_days_ago(50),
        registry_prefix="/authed",
    ))
    # Peer deps package (required peer + optional peer)
    peer_host_json = {"name": "peer-host", "version": "3.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="peer-host",
        version="3.0.0",
        pkg_json=peer_host_json,
        tarball=make_pkg_tarball(peer_host_json, {"index.js": "module.exports = { host: 3 };\n"}),
    ))
    peer_plugin_json = {
        "name": "peer-plugin",
        "version": "1.0.0",
        "main": "index.js",
        "peerDependencies": {"peer-host": "^3.0.0", "opt-peer": "^1.0.0"},
        "peerDependenciesMeta": {"opt-peer": {"optional": True}},
    }
    reg.add_version(MockPkgVersion(
        name="peer-plugin",
        version="1.0.0",
        pkg_json=peer_plugin_json,
        tarball=make_pkg_tarball(
            peer_plugin_json,
            {"index.js": "const h = require('peer-host'); module.exports = { pluginHost: h.host };\n"},
        ),
    ))
    # Wave 5B regression fixtures:
    # P0-2: multi@1.0.0 -> leaf-b@^2.0.0, multi@2.0.0 -> leaf-a@^1.0.0; parent-a & parent-b -> multi@^2.0.0
    m1_pj = {"name": "multi", "version": "1.0.0", "main": "index.js", "dependencies": {"leaf-b": "^2.0.0"}}
    reg.add_version(MockPkgVersion(
        name="multi", version="1.0.0", pkg_json=m1_pj,
        tarball=make_pkg_tarball(m1_pj, {"index.js": "module.exports = { ver: '1.0.0', dep: require('leaf-b')(5) };\n"}),
    ))
    m2_pj = {"name": "multi", "version": "2.0.0", "main": "index.js", "dependencies": {"leaf-a": "^1.0.0"}}
    reg.add_version(MockPkgVersion(
        name="multi", version="2.0.0", pkg_json=m2_pj,
        tarball=make_pkg_tarball(m2_pj, {"index.js": "module.exports = { ver: '2.0.0', dep: require('leaf-a').val };\n"}),
    ))
    for pname in ("parent-a", "parent-b"):
        ppj = {"name": pname, "version": "1.0.0", "main": "index.js", "dependencies": {"multi": "^2.0.0"}}
        reg.add_version(MockPkgVersion(
            name=pname, version="1.0.0", pkg_json=ppj,
            tarball=make_pkg_tarball(ppj, {"index.js": "module.exports = require('multi');\n"}),
        ))
    # P0-5: aaa-plugin declared BEFORE zzz-host
    zh_pj = {"name": "zzz-host", "version": "3.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="zzz-host", version="3.0.0", pkg_json=zh_pj,
        tarball=make_pkg_tarball(zh_pj, {"index.js": "module.exports = { z: 99 };\n"}),
    ))
    ap_pj = {"name": "aaa-plugin", "version": "1.0.0", "main": "index.js", "peerDependencies": {"zzz-host": "^3.0.0"}}
    reg.add_version(MockPkgVersion(
        name="aaa-plugin", version="1.0.0", pkg_json=ap_pj,
        tarball=make_pkg_tarball(ap_pj, {"index.js": "module.exports = { z: require('zzz-host').z };\n"}),
    ))
    # P1-1: peer-split shared-pl under two phost versions (wrap-1 & wrap-2)
    for pv in ("1.0.0", "2.0.0"):
        phpj = {"name": "phost", "version": pv, "main": "index.js"}
        reg.add_version(MockPkgVersion(
            name="phost", version=pv, pkg_json=phpj,
            tarball=make_pkg_tarball(phpj, {"index.js": f"module.exports = '{pv}';\n"}),
        ))
    spl_pj = {"name": "shared-pl", "version": "1.0.0", "main": "index.js", "peerDependencies": {"phost": "*"}}
    reg.add_version(MockPkgVersion(
        name="shared-pl", version="1.0.0", pkg_json=spl_pj,
        tarball=make_pkg_tarball(spl_pj, {"index.js": "module.exports = require('phost');\n"}),
    ))
    for wname, pver in (("wrap-1", "1.0.0"), ("wrap-2", "2.0.0")):
        wpj = {"name": wname, "version": "1.0.0", "main": "index.js", "dependencies": {"phost": pver, "shared-pl": "1.0.0"}}
        reg.add_version(MockPkgVersion(
            name=wname, version="1.0.0", pkg_json=wpj,
            tarball=make_pkg_tarball(wpj, {"index.js": "module.exports = require('shared-pl');\n"}),
        ))
    # P1-6: transitive allowed lifecycle script in GVS (parent-of-built -> built-child)
    bc_pj = {
        "name": "built-child",
        "version": "1.0.0",
        "main": "index.js",
        "scripts": {"postinstall": "node -e \"require('fs').writeFileSync('generated.js', 'module.exports = 777;\\n')\""},
    }
    reg.add_version(MockPkgVersion(
        name="built-child", version="1.0.0", pkg_json=bc_pj,
        tarball=make_pkg_tarball(bc_pj, {"index.js": "module.exports = require('./generated.js');\n"}),
    ))
    pob_pj = {"name": "parent-of-built", "version": "1.0.0", "main": "index.js", "dependencies": {"built-child": "^1.0.0"}}
    reg.add_version(MockPkgVersion(
        name="parent-of-built", version="1.0.0", pkg_json=pob_pj,
        tarball=make_pkg_tarball(pob_pj, {"index.js": "module.exports = { built: require('built-child') };\n"}),
    ))
    # Optional deps with os/cpu filtering
    opt_good_json = {
        "name": "opt-match",
        "version": "1.0.0",
        "main": "index.js",
        "os": [current_node_os()],
        "cpu": [current_node_cpu()],
    }
    reg.add_version(MockPkgVersion(
        name="opt-match",
        version="1.0.0",
        pkg_json=opt_good_json,
        tarball=make_pkg_tarball(opt_good_json, {"index.js": "module.exports = 'platform-match';\n"}),
    ))
    opt_bad_os_json = {
        "name": "opt-wrong-os",
        "version": "1.0.0",
        "main": "index.js",
        "os": [incompatible_os()],
    }
    reg.add_version(MockPkgVersion(
        name="opt-wrong-os",
        version="1.0.0",
        pkg_json=opt_bad_os_json,
        tarball=make_pkg_tarball(opt_bad_os_json, {"index.js": "module.exports = 'wrong-os';\n"}),
    ))
    opt_bad_cpu_json = {
        "name": "opt-wrong-cpu",
        "version": "1.0.0",
        "main": "index.js",
        "cpu": [incompatible_cpu()],
    }
    reg.add_version(MockPkgVersion(
        name="opt-wrong-cpu",
        version="1.0.0",
        pkg_json=opt_bad_cpu_json,
        tarball=make_pkg_tarball(opt_bad_cpu_json, {"index.js": "module.exports = 'wrong-cpu';\n"}),
    ))
    # Bin executable package
    bin_json = {
        "name": "my-cli",
        "version": "1.0.0",
        "main": "index.js",
        "bin": {"my-cli": "bin/cli.js"},
    }
    reg.add_version(MockPkgVersion(
        name="my-cli",
        version="1.0.0",
        pkg_json=bin_json,
        tarball=make_pkg_tarball(
            bin_json,
            {
                "index.js": "module.exports = { cli: true };\n",
                "bin/cli.js": ("#!/usr/bin/env node\nconsole.log('CLI_OK:' + process.argv.slice(2).join(','));\n", 0o755),
            },
        ),
    ))
    # Lifecycle script package (postinstall writes marker file in CWD/pkg)
    life_json = {
        "name": "evil-postinstall",
        "version": "1.0.0",
        "main": "index.js",
        "scripts": {
            "postinstall": "node -e \"require('fs').writeFileSync('postinstall.marker', 'RAN')\"",
        },
    }
    reg.add_version(MockPkgVersion(
        name="evil-postinstall",
        version="1.0.0",
        pkg_json=life_json,
        tarball=make_pkg_tarball(life_json, {"index.js": "module.exports = 'lifecycle-pkg';\n"}),
    ))
    # Corrupted SHA-512 package
    bad_sri_json = {"name": "corrupt-sri", "version": "1.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="corrupt-sri",
        version="1.0.0",
        pkg_json=bad_sri_json,
        tarball=make_pkg_tarball(bad_sri_json, {"index.js": "module.exports = 'tampered';\n"}),
        override_integrity="sha512-" + base64.b64encode(b"\xde\xad\xbe\xef" * 16).decode("ascii"),
    ))
    # Zip-slip malicious tarball (../escape.txt)
    slip_json = {"name": "zip-slip-pkg", "version": "1.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="zip-slip-pkg",
        version="1.0.0",
        pkg_json=slip_json,
        tarball=make_pkg_tarball(
            slip_json,
            {"index.js": "module.exports = 'slip';\n"},
            raw_extra_files={"../escape.txt": (b"PWNED\n", 0o644)},
        ),
    ))
    # Symlink-escape malicious tarball
    sym_json = {"name": "sym-escape-pkg", "version": "1.0.0", "main": "index.js"}
    reg.add_version(MockPkgVersion(
        name="sym-escape-pkg",
        version="1.0.0",
        pkg_json=sym_json,
        tarball=make_pkg_tarball(
            sym_json,
            {"index.js": "module.exports = 'sym';\n"},
            symlinks={"badlink": "../../escape-sym.txt"},
        ),
    ))
    # Medium layered graph (32 packages: mod-00..mod-31 with diamond deps)
    for i in range(32):
        name = f"mod-{i:02d}"
        deps: dict[str, str] = {}
        if i >= 1:
            deps[f"mod-{i - 1:02d}"] = "^1.0.0"
        if i >= 3 and i % 3 == 0:
            deps[f"mod-{i - 3:02d}"] = "^1.0.0"
        if i >= 7 and i % 5 == 0:
            deps[f"mod-{i // 2:02d}"] = "^1.0.0"
        pj = {"name": name, "version": "1.0.0", "main": "index.js"}
        if deps:
            pj["dependencies"] = deps
        req_lines = "".join(f"require('{d}'); " for d in sorted(deps.keys()))
        index_js = f"{req_lines}module.exports = {{ id: {i}, name: '{name}' }};\n"
        reg.add_version(MockPkgVersion(
            name=name,
            version="1.0.0",
            pkg_json=pj,
            tarball=make_pkg_tarball(pj, {"index.js": index_js, "README.md": f"# {name}\n"}),
        ))


# ---------------------------------------------------------------------------
# Test runner framework
# ---------------------------------------------------------------------------

@dataclass
class TestResult:
    category: str
    name: str
    status: str  # PASS, FAIL, SKIP
    elapsed_ms: float
    message: str = ""


class TestCtx:
    def __init__(
        self,
        aorta_bin: str,
        node_bin: str,
        pnpm_bin: str | None,
        registry: MockRegistry,
        base_tmp: Path,
        timeout: int,
        verbose: bool,
    ) -> None:
        self.aorta_bin = aorta_bin
        self.node_bin = node_bin
        self.pnpm_bin = pnpm_bin
        self.registry = registry
        self.base_tmp = base_tmp
        self.timeout = timeout
        self.verbose = verbose

    def make_sandbox(self, label: str) -> tuple[Path, Path, dict[str, str]]:
        """Create isolated (project_dir, home_dir, env) under base_tmp."""
        safe = "".join(c if c.isalnum() or c in "-_" else "_" for c in label)
        root = Path(tempfile.mkdtemp(prefix=f"{safe}_", dir=str(self.base_tmp)))
        proj = root / "project"
        home = root / "home"
        proj.mkdir(parents=True)
        home.mkdir(parents=True)
        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": str(home),
            "XDG_CACHE_HOME": str(home / ".cache"),
            "XDG_DATA_HOME": str(home / ".local" / "share"),
            "XDG_STATE_HOME": str(home / ".local" / "state"),
            "AORTA_STORE_DIR": str(home / ".aorta" / "store" / "v1"),
            "AORTA_CACHE_DIR": str(home / ".aorta" / "cache"),
            "NO_COLOR": "1",
        }
        return proj, home, env

    def write_npmrc(self, proj: Path, registry_url: str | None = None, extra: str = "") -> None:
        lines = [f"registry={registry_url or self.registry.url}"]
        if extra:
            lines.append(extra.strip())
        (proj / ".npmrc").write_text("\n".join(lines) + "\n", encoding="utf-8")

    def write_pkg(self, proj: Path, data: dict) -> None:
        (proj / "package.json").write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")

    def run_cmd(
        self,
        cmd: list[str],
        cwd: Path,
        env: dict[str, str],
        check: bool = False,
        timeout: int | None = None,
    ) -> subprocess.CompletedProcess[str]:
        res = subprocess.run(
            cmd,
            cwd=str(cwd),
            env=env,
            capture_output=True,
            text=True,
            timeout=timeout or self.timeout,
        )
        if self.verbose:
            print(f"    $ {' '.join(cmd)} -> rc={res.returncode}")
            if res.stdout.strip():
                print(f"      stdout: {res.stdout.strip()[:400]}")
            if res.stderr.strip():
                print(f"      stderr: {res.stderr.strip()[:400]}")
        if check and res.returncode != 0:
            raise AssertionError(
                f"Command failed (rc={res.returncode}): {' '.join(cmd)}\n"
                f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
            )
        return res

    def aorta(self, args: list[str], cwd: Path, env: dict[str, str], check: bool = True) -> subprocess.CompletedProcess[str]:
        return self.run_cmd([self.aorta_bin, *args], cwd=cwd, env=env, check=check)

    def assert_node_and_aorta_eval(self, expr: str, expected: str, cwd: Path, env: dict[str, str]) -> None:
        n_res = self.run_cmd([self.node_bin, "-e", expr], cwd=cwd, env=env, check=True)
        assert expected in n_res.stdout, f"Node output missing {expected!r}: got {n_res.stdout!r}"
        a_res = self.run_cmd([self.aorta_bin, "-e", expr], cwd=cwd, env=env, check=True)
        assert expected in a_res.stdout, f"Aorta output missing {expected!r}: got {a_res.stdout!r}"


def skip_test(reason: str) -> None:
    raise _SkipTest(reason)


class _SkipTest(Exception):
    pass


# ---------------------------------------------------------------------------
# E2E Test definitions
# ---------------------------------------------------------------------------

def build_tests(offline_only: bool) -> list[tuple[str, str, Callable[[TestCtx], None]]]:
    tests: list[tuple[str, str, Callable[[TestCtx], None]]] = []

    def add(cat: str, name: str, fn: Callable[[TestCtx], None]) -> None:
        tests.append((cat, name, fn))

    # ---- A. Package shapes & resolution (mock registry) ----
    def t_small_and_transitive(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("small")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-small",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        assert (proj / "pnpm-lock.yaml").exists() or (proj / "aorta.lock").exists()
        ctx.assert_node_and_aorta_eval(
            "const m = require('mid-pkg'); console.log('SUM=' + m.sum + ':' + m.aVer);",
            "SUM=44:1.2.0",
            proj,
            env,
        )

    def t_medium_diamond(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("medium")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-medium",
            "version": "1.0.0",
            "dependencies": {"mod-31": "^1.0.0", "mod-20": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "const m = require('mod-31'); console.log('ID=' + m.id);",
            "ID=31",
            proj,
            env,
        )

    def t_scoped_pkg(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("scoped")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-scoped",
            "version": "1.0.0",
            "dependencies": {"@acme/greeter": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "console.log(require('@acme/greeter')('aorta'));",
            "hello aorta",
            proj,
            env,
        )

    def t_peer_deps(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("peers")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-peers",
            "version": "1.0.0",
            "dependencies": {"peer-plugin": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "console.log('PEER=' + require('peer-plugin').pluginHost);",
            "PEER=3",
            proj,
            env,
        )

    def t_optional_os_cpu(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("optional_os_cpu")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-optional",
            "version": "1.0.0",
            "optionalDependencies": {
                "opt-match": "^1.0.0",
                "opt-wrong-os": "^1.0.0",
                "opt-wrong-cpu": "^1.0.0",
            },
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "console.log(require('opt-match'));",
            "platform-match",
            proj,
            env,
        )
        assert not (proj / "node_modules" / "opt-wrong-os").exists(), "opt-wrong-os should be skipped"
        assert not (proj / "node_modules" / "opt-wrong-cpu").exists(), "opt-wrong-cpu should be skipped"

    def t_bin_executable(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("bin_exec")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-bin",
            "version": "1.0.0",
            "dependencies": {"my-cli": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        bin_path = proj / "node_modules" / ".bin" / "my-cli"
        assert bin_path.exists(), f"Missing bin shim: {bin_path}"
        assert os.access(bin_path, os.X_OK), f"Bin shim not executable: {bin_path}"
        res = ctx.run_cmd([str(bin_path), "a", "b"], proj, env, check=True)
        assert "CLI_OK:a,b" in res.stdout, f"Unexpected bin stdout: {res.stdout!r}"

    add("shapes", "small_transitive", t_small_and_transitive)
    add("shapes", "medium_diamond_32", t_medium_diamond)
    add("shapes", "scoped_package", t_scoped_pkg)
    add("shapes", "peer_dependencies", t_peer_deps)
    add("shapes", "optional_os_cpu_filter", t_optional_os_cpu)
    add("shapes", "bin_executable_shim", t_bin_executable)

    # ---- B. Linker modes & dual runtime verification ----
    for mode_label, extra_flags in (
        ("gvs", ["--node-linker", "gvs"]),
        ("isolated", ["--node-linker", "isolated"]),
        ("hoisted", ["--node-linker", "hoisted"]),
        ("shamefully_hoist", ["--shamefully-hoist"]),
    ):
        def _make_linker_test(flags: list[str], label: str) -> Callable[[TestCtx], None]:
            def _test(ctx: TestCtx) -> None:
                proj, _, env = ctx.make_sandbox(f"linker_{label}")
                ctx.write_npmrc(proj)
                ctx.write_pkg(proj, {
                    "name": f"e2e-linker-{label}",
                    "version": "1.0.0",
                    "dependencies": {"mid-pkg": "^1.0.0", "@acme/greeter": "^1.0.0"},
                })
                ctx.aorta(["install", *flags], proj, env)
                ctx.assert_node_and_aorta_eval(
                    "console.log(require('mid-pkg').sum + ':' + require('@acme/greeter')('ok'));",
                    "44:hello ok",
                    proj,
                    env,
                )
                if label == "shamefully_hoist":
                    assert (proj / "node_modules" / "leaf-a").exists(), "shamefully-hoist should expose transitive leaf-a"
            return _test
        add("linkers", f"dual_runtime_{mode_label}", _make_linker_test(extra_flags, mode_label))

    # ---- C. Full CLI command matrix ----
    def t_cli_install_add_rm_update(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("cli_crud")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-crud",
            "version": "1.0.0",
            "dependencies": {"updatable-pkg": "1.0.0"},
        })
        ctx.aorta(["i"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('updatable-pkg'));", "1.0.0", proj, env)
        # Re-install no-op + frozen lockfile
        ctx.aorta(["install", "--frozen-lockfile"], proj, env)
        # Add dev, optional, exact
        ctx.aorta(["add", "-D", "leaf-a"], proj, env)
        ctx.aorta(["add", "-O", "opt-match"], proj, env)
        ctx.aorta(["add", "-E", "leaf-b@2.0.0"], proj, env)
        pkg = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "leaf-a" in pkg.get("devDependencies", {}), f"missing devDep: {pkg}"
        assert "opt-match" in pkg.get("optionalDependencies", {}), f"missing optDep: {pkg}"
        assert pkg.get("dependencies", {}).get("leaf-b") == "2.0.0", f"expected exact 2.0.0: {pkg}"
        # Remove
        ctx.aorta(["rm", "leaf-b"], proj, env)
        pkg = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "leaf-b" not in pkg.get("dependencies", {}), "leaf-b should be removed"
        # Update within range vs --latest
        pkg["dependencies"]["updatable-pkg"] = "^1.0.0"
        ctx.write_pkg(proj, pkg)
        ctx.aorta(["update", "updatable-pkg"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('updatable-pkg'));", "1.1.0", proj, env)

    def t_cli_run_staleness_and_shorthand(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("cli_run")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-run",
            "version": "1.0.0",
            "dependencies": {"my-cli": "^1.0.0"},
            "scripts": {
                "premyscript": "node -e \"console.log('PRE_OK')\"",
                "myscript": "my-cli from-script",
                "postmyscript": "node -e \"console.log('POST_OK')\"",
                "evt": "node -e \"console.log('EVT=' + process.env.npm_lifecycle_event)\"",
            },
        })
        # Deliberately run WITHOUT prior install to test staleness check / auto-sync
        res = ctx.aorta(["run", "myscript"], proj, env)
        assert "CLI_OK:from-script" in res.stdout, f"run failed: {res.stdout!r} {res.stderr!r}"
        # Shorthand invocation
        res2 = ctx.aorta(["evt"], proj, env)
        assert "EVT=evt" in res2.stdout, f"shorthand failed: {res2.stdout!r}"
        # File-safety guard: existing .js file runs as JS, not script
        (proj / "myscript.js").write_text("console.log('JS_FILE_OK');\n", encoding="utf-8")
        res3 = ctx.aorta(["myscript.js"], proj, env)
        assert "JS_FILE_OK" in res3.stdout, f"JS file guard failed: {res3.stdout!r}"

    def t_cli_exec_and_dlx(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("cli_exec_dlx")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-exec",
            "version": "1.0.0",
            "dependencies": {"my-cli": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        res = ctx.aorta(["exec", "my-cli", "hi"], proj, env)
        assert "CLI_OK:hi" in res.stdout, f"exec failed: {res.stdout!r}"
        dlx_res = ctx.aorta(["dlx", "my-cli", "ephemeral"], proj, env)
        assert "CLI_OK:ephemeral" in dlx_res.stdout, f"dlx failed: {dlx_res.stdout!r}"
        x_res = ctx.aorta(["x", "my-cli", "alias"], proj, env)
        assert "CLI_OK:alias" in x_res.stdout, f"x alias failed: {x_res.stdout!r}"

    def t_cli_inspect_commands(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("cli_inspect")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-inspect",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0", "updatable-pkg": "1.0.0"},
            "devDependencies": {"@acme/greeter": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        ls_res = ctx.aorta(["ls"], proj, env)
        assert "mid-pkg" in ls_res.stdout, f"ls missing mid-pkg: {ls_res.stdout!r}"
        why_res = ctx.aorta(["why", "leaf-a"], proj, env)
        assert "mid-pkg" in why_res.stdout and "leaf-a" in why_res.stdout, f"why unexpected: {why_res.stdout!r}"
        out_res = ctx.aorta(["outdated"], proj, env, check=False)
        assert "updatable-pkg" in out_res.stdout, f"outdated missing updatable-pkg: {out_res.stdout!r} {out_res.stderr!r}"
        # Prune --prod removes devDependencies
        ctx.aorta(["prune", "--prod"], proj, env)
        assert not (proj / "node_modules" / "@acme" / "greeter").exists(), "prune --prod should remove devDep"
        assert (proj / "node_modules" / "mid-pkg").exists(), "prune --prod should keep prod dep"
        # Verify clean install
        ctx.aorta(["verify"], proj, env)

    def t_cli_init_pack_store_config_cache(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("cli_meta")
        ctx.aorta(["init", "-y"], proj, env)
        assert (proj / "package.json").exists(), "init did not create package.json"
        (proj / "index.js").write_text("module.exports = 1;\n", encoding="utf-8")
        ctx.aorta(["pack"], proj, env)
        tgzs = list(proj.glob("*.tgz"))
        assert tgzs, "pack did not produce a .tgz"
        with tarfile.open(tgzs[0], "r:gz") as tf:
            names = tf.getnames()
        assert any(n.endswith("package.json") for n in names), f"packed tarball missing package.json: {names}"
        # Store subcommands
        sp = ctx.aorta(["store", "path"], proj, env)
        assert sp.stdout.strip(), "store path returned empty output"
        ctx.aorta(["store", "status"], proj, env)
        ctx.aorta(["store", "prune"], proj, env)
        # Config subcommands (project location)
        ctx.aorta(["config", "set", "node-linker", "hoisted", "--location=project"], proj, env)
        cg = ctx.aorta(["config", "get", "node-linker"], proj, env)
        assert "hoisted" in cg.stdout, f"config get mismatch: {cg.stdout!r}"
        cl = ctx.aorta(["config", "list"], proj, env)
        assert "node-linker" in cl.stdout, f"config list missing key: {cl.stdout!r}"
        # pm cache subcommands
        cd = ctx.aorta(["pm", "cache", "dir"], proj, env)
        assert cd.stdout.strip(), "pm cache dir empty"
        ctx.aorta(["pm", "cache", "ls"], proj, env)
        ctx.aorta(["pm", "cache", "clean"], proj, env)

    add("cli", "install_add_remove_update", t_cli_install_add_rm_update)
    add("cli", "run_staleness_shorthand_guard", t_cli_run_staleness_and_shorthand)
    add("cli", "exec_and_dlx", t_cli_exec_and_dlx)
    add("cli", "ls_why_outdated_prune_verify", t_cli_inspect_commands)
    add("cli", "init_pack_store_config_cache", t_cli_init_pack_store_config_cache)

    # ---- D. Security tests ----
    def t_sec_postinstall_blocked_default(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_postinstall_deny")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-deny",
            "version": "1.0.0",
            "dependencies": {"evil-postinstall": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        markers = list(proj.rglob("postinstall.marker"))
        assert not markers, f"Untrusted postinstall executed! Found: {markers}"

    def t_sec_postinstall_only_built(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_only_built")
        ctx.write_npmrc(proj)
        (proj / "pnpm-workspace.yaml").write_text("onlyBuiltDependencies:\n  - evil-postinstall\n", encoding="utf-8")
        ctx.write_pkg(proj, {
            "name": "e2e-sec-onlybuilt",
            "version": "1.0.0",
            "dependencies": {"evil-postinstall": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        markers = list(proj.rglob("postinstall.marker"))
        assert markers, "onlyBuiltDependencies should have allowed postinstall to run"

    def t_sec_postinstall_trusted_deps(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_trusted")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-trusted",
            "version": "1.0.0",
            "dependencies": {"evil-postinstall": "^1.0.0"},
            "trustedDependencies": ["evil-postinstall"],
        })
        ctx.aorta(["install"], proj, env)
        markers = list(proj.rglob("postinstall.marker"))
        assert markers, "trustedDependencies should have allowed postinstall to run"

    def t_sec_postinstall_allow_scripts(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_allow_scripts")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-allowflag",
            "version": "1.0.0",
            "dependencies": {"evil-postinstall": "^1.0.0"},
        })
        ctx.aorta(["install", "--allow-scripts"], proj, env)
        markers = list(proj.rglob("postinstall.marker"))
        assert markers, "--allow-scripts should have allowed postinstall to run"

    def t_sec_min_release_age(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_min_age")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-age",
            "version": "1.0.0",
            "dependencies": {"cooldown-pkg": "^1.0.0"},
        })
        # cooldown-pkg@1.1.0 is 1 day old; 1.0.0 is 40 days old.
        # Architecture spec accepts duration suffix '7d' (7 days).
        ctx.aorta(["install", "--min-release-age", "7d"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('cooldown-pkg'));", "1.0.0", proj, env)

    def t_sec_corrupt_sha512(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_bad_sri")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-sri",
            "version": "1.0.0",
            "dependencies": {"corrupt-sri": "^1.0.0"},
        })
        res = ctx.aorta(["install"], proj, env, check=False)
        assert res.returncode != 0, "Corrupted SHA-512 integrity must fail install"
        assert not (proj / "node_modules" / "corrupt-sri").exists(), "Corrupt package must not be linked"

    def t_sec_zip_slip_rejected(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_zip_slip")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-slip",
            "version": "1.0.0",
            "dependencies": {"zip-slip-pkg": "^1.0.0"},
        })
        res = ctx.aorta(["install"], proj, env, check=False)
        assert res.returncode != 0, "Zip-slip tarball must be rejected"
        escaped = list(proj.parent.rglob("escape.txt"))
        assert not escaped, f"Zip-slip escaped file created: {escaped}"

    def t_sec_symlink_escape_rejected(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_sym_escape")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-sym",
            "version": "1.0.0",
            "dependencies": {"sym-escape-pkg": "^1.0.0"},
        })
        res = ctx.aorta(["install"], proj, env, check=False)
        assert res.returncode != 0, "Symlink-escape tarball must be rejected"

    def t_sec_verify_detects_tamper(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("sec_verify_tamper")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "e2e-sec-verify",
            "version": "1.0.0",
            "dependencies": {"leaf-a": "^1.0.0"},
        })
        ctx.aorta(["install", "--node-linker", "hoisted"], proj, env)
        ctx.aorta(["verify"], proj, env)
        target = proj / "node_modules" / "leaf-a" / "index.js"
        assert target.exists(), f"Expected installed file at {target}"
        target.write_text("module.exports = { tampered: true };\n", encoding="utf-8")
        res = ctx.aorta(["verify"], proj, env, check=False)
        assert res.returncode != 0, "aorta verify must fail when an installed file is tampered"

    add("security", "postinstall_blocked_by_default", t_sec_postinstall_blocked_default)
    add("security", "postinstall_onlyBuiltDependencies", t_sec_postinstall_only_built)
    add("security", "postinstall_trustedDependencies", t_sec_postinstall_trusted_deps)
    add("security", "postinstall_allow_scripts_flag", t_sec_postinstall_allow_scripts)
    add("security", "min_release_age_rejects_recent", t_sec_min_release_age)
    add("security", "corrupt_sha512_rejected", t_sec_corrupt_sha512)
    add("security", "zip_slip_tarball_rejected", t_sec_zip_slip_rejected)
    add("security", "symlink_escape_rejected", t_sec_symlink_escape_rejected)
    add("security", "verify_fails_on_tamper", t_sec_verify_detects_tamper)

    # ---- E. Literal drop-in pnpm parity ----
    def t_parity_argv0_symlinks(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("parity_argv0")
        ctx.write_npmrc(proj)
        sym_dir = proj.parent / "shims"
        sym_dir.mkdir(parents=True)
        pnpm_sym = sym_dir / "pnpm"
        pnpx_sym = sym_dir / "pnpx"
        aubr_sym = sym_dir / "aubr"
        os.symlink(ctx.aorta_bin, pnpm_sym)
        os.symlink(ctx.aorta_bin, pnpx_sym)
        os.symlink(ctx.aorta_bin, aubr_sym)
        ctx.write_pkg(proj, {
            "name": "e2e-argv0",
            "version": "1.0.0",
            "dependencies": {"leaf-a": "^1.0.0"},
            "scripts": {"hi": "node -e \"console.log('AUBR_OK')\""},
        })
        ctx.run_cmd([str(pnpm_sym), "install"], proj, env, check=True)
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a').val);", "42", proj, env)
        dlx_res = ctx.run_cmd([str(pnpx_sym), "my-cli", "via-pnpx"], proj, env, check=True)
        assert "CLI_OK:via-pnpx" in dlx_res.stdout, f"pnpx unexpected: {dlx_res.stdout!r}"
        aubr_res = ctx.run_cmd([str(aubr_sym), "hi"], proj, env, check=True)
        assert "AUBR_OK" in aubr_res.stdout, f"aubr unexpected: {aubr_res.stdout!r}"
        # Existing Aorta JS CLI unaffected
        js_res = ctx.aorta(["-e", "console.log(40 + 2)"], proj, env)
        assert "42" in js_res.stdout, f"aorta -e broken: {js_res.stdout!r}"

    def _create_mock_monorepo(ctx: TestCtx, proj: Path) -> None:
        ctx.write_npmrc(proj)
        (proj / "pnpm-workspace.yaml").write_text(
            "packages:\n"
            "  - 'packages/*'\n"
            "catalog:\n"
            "  leaf-a: ^1.0.0\n"
            "catalogs:\n"
            "  utils:\n"
            "    leaf-b: ^2.0.0\n"
            "overrides:\n"
            "  updatable-pkg: 1.0.0\n",
            encoding="utf-8",
        )
        ctx.write_pkg(proj, {
            "name": "mono-root",
            "private": True,
            "pnpm": {"overrides": {"updatable-pkg": "1.0.0"}},
        })
        core = proj / "packages" / "core"
        app = proj / "packages" / "app"
        web = proj / "packages" / "web"
        for d in (core, app, web):
            d.mkdir(parents=True)
        ctx.write_pkg(core, {
            "name": "@mono/core",
            "version": "1.0.0",
            "main": "index.js",
            "dependencies": {"leaf-a": "catalog:", "updatable-pkg": "^1.0.0"},
            "scripts": {"build": "node -e \"console.log('ORDER:core')\""},
        })
        (core / "index.js").write_text(
            "const a = require('leaf-a'); const u = require('updatable-pkg');\n"
            "module.exports = { coreVal: a.val, overridden: u };\n",
            encoding="utf-8",
        )
        ctx.write_pkg(app, {
            "name": "@mono/app",
            "version": "1.0.0",
            "main": "index.js",
            "dependencies": {"@mono/core": "workspace:*", "leaf-b": "catalog:utils"},
            "scripts": {
                "build": "node -e \"console.log('ORDER:app')\"",
                "onlyapp": "node -e \"console.log('ONLY_APP')\"",
            },
        })
        (app / "index.js").write_text(
            "const c = require('@mono/core'); const b = require('leaf-b');\n"
            "module.exports = { total: c.coreVal + b(4), overridden: c.overridden };\n",
            encoding="utf-8",
        )
        ctx.write_pkg(web, {
            "name": "@mono/web",
            "version": "1.0.0",
            "main": "index.js",
            "dependencies": {"@mono/app": "workspace:^"},
            "scripts": {"build": "node -e \"console.log('ORDER:web')\""},
        })
        (web / "index.js").write_text(
            "module.exports = require('@mono/app');\n",
            encoding="utf-8",
        )

    def t_parity_monorepo_features(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("parity_mono")
        _create_mock_monorepo(ctx, proj)
        ctx.aorta(["install"], proj, env)
        # Verify workspace:*, workspace:^, catalog:, catalog:utils, overrides
        ctx.assert_node_and_aorta_eval(
            "const w = require('./index.js'); console.log('MONO=' + w.total + ':' + w.overridden);",
            "MONO=50:1.0.0",
            proj / "packages" / "web",
            env,
        )
        # -r run topological execution order
        r_res = ctx.aorta(["-r", "run", "build"], proj, env)
        out = r_res.stdout
        i_core = out.find("ORDER:core")
        i_app = out.find("ORDER:app")
        i_web = out.find("ORDER:web")
        assert 0 <= i_core < i_app < i_web, f"Wrong topo order in output:\n{out}"
        # --filter variants
        f_exact = ctx.aorta(["--filter", "@mono/app", "run", "build"], proj, env)
        assert "ORDER:app" in f_exact.stdout and "ORDER:web" not in f_exact.stdout, f_exact.stdout
        f_deps = ctx.aorta(["--filter", "@mono/app...", "run", "build"], proj, env)
        assert "ORDER:core" in f_deps.stdout and "ORDER:app" in f_deps.stdout and "ORDER:web" not in f_deps.stdout, f_deps.stdout
        f_dependents = ctx.aorta(["--filter", "...@mono/app", "run", "build"], proj, env)
        assert "ORDER:app" in f_dependents.stdout and "ORDER:web" in f_dependents.stdout and "ORDER:core" not in f_dependents.stdout, f_dependents.stdout
        f_dir = ctx.aorta(["--filter", "{./packages/core}", "run", "build"], proj, env)
        assert "ORDER:core" in f_dir.stdout and "ORDER:app" not in f_dir.stdout, f_dir.stdout
        f_neg = ctx.aorta(["-r", "--filter", "!@mono/web", "run", "build"], proj, env)
        assert "ORDER:core" in f_neg.stdout and "ORDER:app" in f_neg.stdout and "ORDER:web" not in f_neg.stdout, f_neg.stdout
        # -C / --dir
        c_res = ctx.aorta(["-C", str(proj / "packages" / "app"), "run", "onlyapp"], proj.parent, env)
        assert "ONLY_APP" in c_res.stdout, c_res.stdout
        # --if-present
        ctx.aorta(["-r", "run", "--if-present", "onlyapp"], proj, env)

    def t_parity_lockfile_roundtrip_pnpm(ctx: TestCtx) -> None:
        if offline_only:
            skip_test("--offline-only specified")
        if not ctx.pnpm_bin:
            skip_test("live pnpm binary not found")
        # Single-pkg bidirectional round-trip against mock registry
        proj_a, _, env = ctx.make_sandbox("rt_single_a")
        ctx.write_npmrc(proj_a)
        ctx.write_pkg(proj_a, {
            "name": "rt-single",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0", "@acme/greeter": "^1.0.0"},
        })
        # (a) pnpm -> delete node_modules -> aorta --frozen-lockfile
        ctx.run_cmd([ctx.pnpm_bin, "install"], proj_a, env, check=True)
        assert (proj_a / "pnpm-lock.yaml").exists()
        shutil.rmtree(proj_a / "node_modules")
        ctx.aorta(["install", "--frozen-lockfile"], proj_a, env)
        ctx.assert_node_and_aorta_eval("console.log(require('mid-pkg').sum);", "44", proj_a, env)
        # (b) aorta -> delete node_modules -> pnpm --frozen-lockfile
        proj_b, _, env_b = ctx.make_sandbox("rt_single_b")
        ctx.write_npmrc(proj_b)
        ctx.write_pkg(proj_b, {
            "name": "rt-single-b",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0", "@acme/greeter": "^1.0.0"},
        })
        ctx.aorta(["install"], proj_b, env_b)
        assert (proj_b / "pnpm-lock.yaml").exists(), "aorta should generate pnpm-lock.yaml"
        shutil.rmtree(proj_b / "node_modules")
        ctx.run_cmd([ctx.pnpm_bin, "install", "--frozen-lockfile"], proj_b, env_b, check=True)
        ctx.run_cmd([ctx.node_bin, "-e", "if (require('mid-pkg').sum !== 44) process.exit(1)"], proj_b, env_b, check=True)
        # Monorepo bidirectional round-trip
        mono_a, _, env_ma = ctx.make_sandbox("rt_mono_a")
        _create_mock_monorepo(ctx, mono_a)
        ctx.run_cmd([ctx.pnpm_bin, "install"], mono_a, env_ma, check=True)
        for nm in mono_a.rglob("node_modules"):
            if nm.is_dir():
                shutil.rmtree(nm)
        ctx.aorta(["install", "--frozen-lockfile"], mono_a, env_ma)
        ctx.assert_node_and_aorta_eval(
            "console.log(require('./index.js').total + ':' + require('./index.js').overridden);",
            "50:1.0.0",
            mono_a / "packages" / "web",
            env_ma,
        )
        mono_b, _, env_mb = ctx.make_sandbox("rt_mono_b")
        _create_mock_monorepo(ctx, mono_b)
        ctx.aorta(["install"], mono_b, env_mb)
        for nm in mono_b.rglob("node_modules"):
            if nm.is_dir():
                shutil.rmtree(nm)
        ctx.run_cmd([ctx.pnpm_bin, "install", "--frozen-lockfile"], mono_b, env_mb, check=True)

    def t_parity_multi_lockfiles(ctx: TestCtx) -> None:
        pv_a = ctx.registry.packages["leaf-a"]["1.2.0"]
        # 1. package-lock.json v3
        proj_npm, _, env = ctx.make_sandbox("lf_npm")
        ctx.write_npmrc(proj_npm)
        ctx.write_pkg(proj_npm, {"name": "lf-npm", "version": "1.0.0", "dependencies": {"leaf-a": "^1.0.0"}})
        (proj_npm / "package-lock.json").write_text(json.dumps({
            "name": "lf-npm",
            "version": "1.0.0",
            "lockfileVersion": 3,
            "requires": True,
            "packages": {
                "": {"name": "lf-npm", "version": "1.0.0", "dependencies": {"leaf-a": "^1.0.0"}},
                "node_modules/leaf-a": {
                    "version": "1.2.0",
                    "resolved": f"{ctx.registry.url}/leaf-a/-/leaf-a-1.2.0.tgz",
                    "integrity": pv_a.integrity,
                },
            },
        }, indent=2), encoding="utf-8")
        ctx.aorta(["install"], proj_npm, env)
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a').version);", "1.2.0", proj_npm, env)

        # 2. bun.lock v2 JSONC
        proj_bun, _, env_b = ctx.make_sandbox("lf_bun")
        ctx.write_npmrc(proj_bun)
        ctx.write_pkg(proj_bun, {"name": "lf-bun", "version": "1.0.0", "dependencies": {"leaf-a": "^1.0.0"}})
        (proj_bun / "bun.lock").write_text(
            '{\n'
            '  "lockfileVersion": 2,\n'
            '  "configVersion": 1,\n'
            '  "workspaces": {\n'
            '    "": { "name": "lf-bun", "dependencies": { "leaf-a": "^1.0.0", }, },\n'
            '  },\n'
            '  "packages": {\n'
            f'    "leaf-a": ["leaf-a@1.2.0", "", {{}}, "{pv_a.integrity}"],\n'
            '  },\n'
            '}\n',
            encoding="utf-8",
        )
        ctx.aorta(["install"], proj_bun, env_b)
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a').version);", "1.2.0", proj_bun, env_b)

        # 3. aube-lock.yaml v9.0
        proj_aube, _, env_au = ctx.make_sandbox("lf_aube")
        ctx.write_npmrc(proj_aube)
        ctx.write_pkg(proj_aube, {"name": "lf-aube", "version": "1.0.0", "dependencies": {"leaf-a": "^1.0.0"}})
        (proj_aube / "aube-lock.yaml").write_text(
            "lockfileVersion: '9.0'\n\n"
            "settings:\n  autoInstallPeers: true\n  excludeLinksFromLockfile: false\n\n"
            "importers:\n\n  .:\n    dependencies:\n      leaf-a:\n        specifier: ^1.0.0\n        version: 1.2.0\n\n"
            "packages:\n\n  leaf-a@1.2.0:\n"
            f"    resolution: {{integrity: {pv_a.integrity}}}\n\n"
            "snapshots:\n\n  leaf-a@1.2.0: {}\n",
            encoding="utf-8",
        )
        ctx.aorta(["install"], proj_aube, env_au)
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a').version);", "1.2.0", proj_aube, env_au)

        # 4. aorta.lock round-trip
        proj_al, _, env_al = ctx.make_sandbox("lf_aorta")
        ctx.write_npmrc(proj_al)
        ctx.write_pkg(proj_al, {"name": "lf-aorta", "version": "1.0.0", "dependencies": {"leaf-a": "^1.0.0"}})
        ctx.aorta(["install", "--lockfile-format", "aorta"], proj_al, env_al)
        assert (proj_al / "aorta.lock").exists(), "expected aorta.lock to be generated"
        shutil.rmtree(proj_al / "node_modules")
        ctx.aorta(["install", "--frozen-lockfile"], proj_al, env_al)
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a').version);", "1.2.0", proj_al, env_al)

    def t_parity_npmrc_config_and_env(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("parity_npmrc")
        env["TEST_NPM_TOKEN"] = "secret-tok-12345"
        host_port = f"127.0.0.1:{ctx.registry.port}"
        npmrc = (
            f"registry={ctx.registry.url}\n"
            f"@private:registry={ctx.registry.scoped_url}\n"
            f"@authed:registry={ctx.registry.auth_url}\n"
            f"//{host_port}/authed/:_authToken=${{TEST_NPM_TOKEN}}\n"
            "node-linker=isolated\n"
            "shamefully-hoist=true\n"
            "ignore-scripts=true\n"
            "minimum-release-age=7d\n"
        )
        (proj / ".npmrc").write_text(npmrc, encoding="utf-8")
        ctx.write_pkg(proj, {
            "name": "e2e-npmrc",
            "version": "1.0.0",
            "dependencies": {
                "mid-pkg": "^1.0.0",
                "@private/secret-lib": "^1.0.0",
                "@authed/token-pkg": "^1.0.0",
                "cooldown-pkg": "^1.0.0",
                "evil-postinstall": "^1.0.0",
            },
        })
        ctx.registry.clear_requests()
        ctx.aorta(["install"], proj, env)
        # Scoped + authed packages resolved from their configured registries
        ctx.assert_node_and_aorta_eval(
            "console.log(require('@private/secret-lib') + ':' + require('@authed/token-pkg') + ':' + require('cooldown-pkg'));",
            "from-private-registry:authed-ok:1.0.0",
            proj,
            env,
        )
        # shamefully-hoist=true exposed transitive leaf-a
        assert (proj / "node_modules" / "leaf-a").exists(), "npmrc shamefully-hoist did not hoist leaf-a"
        # ignore-scripts=true blocked postinstall
        assert not list(proj.rglob("postinstall.marker")), "npmrc ignore-scripts failed to block postinstall"
        # Authorization header with expanded env token reached /authed/
        auth_hits = [r for r in ctx.registry.get_requests() if r.path.startswith("/authed/") and r.authorization == "Bearer secret-tok-12345"]
        assert auth_hits, "Expected Bearer token header expansion for /authed/ registry"

    add("parity", "argv0_symlinks_and_js_guard", t_parity_argv0_symlinks)
    add("parity", "monorepo_catalogs_overrides_filter_topo", t_parity_monorepo_features)
    add("parity", "pnpm_lock_v9_bidirectional_roundtrip", t_parity_lockfile_roundtrip_pnpm)
    add("parity", "multi_lockfile_interop", t_parity_multi_lockfiles)
    add("parity", "npmrc_scoped_auth_env_flags", t_parity_npmrc_config_and_env)

    # ---- F. Real npm registry tests (default ON; skip with --offline-only) ----
    if not offline_only:
        def t_live_npm_single_and_esm(ctx: TestCtx) -> None:
            proj, _, env = ctx.make_sandbox("live_single")
            ctx.write_pkg(proj, {
                "name": "e2e-live-single",
                "version": "1.0.0",
                "dependencies": {
                    "@sindresorhus/is": "^7.0.0",
                    "commander": "^13.1.0",
                    "is-odd": "^3.0.1",
                    "ms": "^2.1.3",
                    "picocolors": "^1.1.1",
                    "semver": "^7.7.1",
                },
            })
            ctx.aorta(["install"], proj, env)
            ctx.assert_node_and_aorta_eval(
                "console.log(require('is-odd')(3) + ':' + require('ms')('1s') + ':' + require('semver').valid('7.8.6'));",
                "true:1000:7.8.6",
                proj,
                env,
            )
            # ESM import check in Node
            ctx.run_cmd(
                [ctx.node_bin, "--input-type=module", "-e", "import is from '@sindresorhus/is'; if (!is.string('hi')) process.exit(1); console.log('ESM_OK');"],
                proj,
                env,
                check=True,
            )
            sem = proj / "node_modules" / ".bin" / "semver"
            assert sem.exists(), "missing .bin/semver"
            sres = ctx.run_cmd([str(sem), "-r", "^7.0.0", "7.8.6"], proj, env, check=True)
            assert "7.8.6" in sres.stdout, f".bin/semver unexpected output: {sres.stdout!r}"

        def t_live_npm_pnpm_roundtrip(ctx: TestCtx) -> None:
            if not ctx.pnpm_bin:
                skip_test("live pnpm binary not found")
            proj, _, env = ctx.make_sandbox("live_rt")
            ctx.write_pkg(proj, {
                "name": "e2e-live-rt",
                "version": "1.0.0",
                "dependencies": {
                    "commander": "^13.1.0",
                    "is-odd": "^3.0.1",
                    "ms": "^2.1.3",
                    "picocolors": "^1.1.1",
                    "semver": "^7.7.1",
                },
            })
            ctx.run_cmd([ctx.pnpm_bin, "install"], proj, env, check=True)
            shutil.rmtree(proj / "node_modules")
            ctx.aorta(["install", "--frozen-lockfile"], proj, env)
            ctx.assert_node_and_aorta_eval("console.log(require('is-odd')(5));", "true", proj, env)

            proj2, _, env2 = ctx.make_sandbox("live_rt_b")
            ctx.write_pkg(proj2, {
                "name": "e2e-live-rt-b",
                "version": "1.0.0",
                "dependencies": {
                    "commander": "^13.1.0",
                    "is-odd": "^3.0.1",
                    "ms": "^2.1.3",
                    "picocolors": "^1.1.1",
                    "semver": "^7.7.1",
                },
            })
            ctx.aorta(["install"], proj2, env2)
            shutil.rmtree(proj2 / "node_modules")
            ctx.run_cmd([ctx.pnpm_bin, "install", "--frozen-lockfile"], proj2, env2, check=True)

        add("live_npm", "single_cjs_esm_and_bin", t_live_npm_single_and_esm)
        add("live_npm", "pnpm_lock_v9_roundtrip", t_live_npm_pnpm_roundtrip)

    # ------------------------------------------------------------------
    # Wave 5B Adversarial P0/P1 Regression Tests
    # ------------------------------------------------------------------
    def t_reg_p0_2_filtered_packument_override(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p0_2")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p0-2",
            "version": "1.0.0",
            "dependencies": {"parent-a": "^1.0.0", "parent-b": "^1.0.0"},
            "pnpm": {"overrides": {"parent-b>multi": "1.0.0"}},
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "const a = require('parent-a'); const b = require('parent-b'); console.log(a.ver + ':' + a.dep + '|' + b.ver + ':' + b.dep);",
            "2.0.0:42|1.0.0:10",
            proj,
            env,
        )

    def t_reg_p0_3_verify_transitive_all_linkers(ctx: TestCtx) -> None:
        for linker in ("gvs", "isolated", "hoisted"):
            proj, _, env = ctx.make_sandbox(f"reg_p0_3_{linker}")
            ctx.write_npmrc(proj)
            ctx.write_pkg(proj, {
                "name": f"reg-p0-3-{linker}",
                "version": "1.0.0",
                "dependencies": {"mid-pkg": "^1.0.0"},
            })
            ctx.aorta(["install", "--node-linker", linker], proj, env)
            ctx.aorta(["verify", "--node-linker", linker], proj, env)

            # Locate transitive leaf-a/index.js via Node require.resolve!
            r_path = ctx.run_cmd(
                [ctx.node_bin, "-e", "const midDir = require('path').dirname(require.resolve('mid-pkg/package.json')); console.log(require.resolve('leaf-a/index.js', { paths: [midDir] }));"],
                proj, env, check=True,
            ).stdout.strip()
            leaf_index = Path(r_path)
            orig_bytes = leaf_index.read_bytes()

            # 1. Tamper transitive leaf-a/index.js -> verify MUST fail!
            leaf_index.write_text("module.exports = { tampered: true };\n", encoding="utf-8")
            bad_res = ctx.aorta(["verify", "--node-linker", linker], proj, env, check=False)
            assert bad_res.returncode != 0, f"P0-3 ({linker}): verify missed transitive tamper at {leaf_index}"

            # 2. Restore original, then inject unexpected extra file -> verify MUST fail!
            leaf_index.write_bytes(orig_bytes)
            extra = leaf_index.parent / "injected-evil.js"
            extra.write_text("console.log('evil');\n", encoding="utf-8")
            extra_res = ctx.aorta(["verify", "--node-linker", linker], proj, env, check=False)
            assert extra_res.returncode != 0, f"P0-3 ({linker}): verify missed injected file {extra}"
            extra.unlink()

            # 3. Clean again -> verify MUST pass!
            ctx.aorta(["verify", "--node-linker", linker], proj, env)

    def t_reg_p0_4_state_security_invalidation(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p0_4")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p0-4",
            "version": "1.0.0",
            "dependencies": {"cooldown-pkg": "^1.0.0", "evil-postinstall": "^1.0.0"},
        })
        # 1. Default install: installs 1.1.0, blocks evil-postinstall
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('cooldown-pkg'));", "1.1.0", proj, env)
        markers_before = list(proj.rglob("postinstall.marker"))
        assert len(markers_before) == 0, f"unexpected marker before --allow-scripts: {markers_before}"

        # 2. Re-run with --allow-scripts: MUST invalidate .aorta-state and run postinstall!
        ctx.aorta(["install", "--allow-scripts"], proj, env)
        markers_after = list(proj.rglob("postinstall.marker"))
        assert len(markers_after) >= 1, "P0-4: --allow-scripts hit stale .aorta-state and skipped postinstall!"

        # 3. Re-run with --min-release-age 7d: MUST invalidate .aorta-state and downgrade cooldown-pkg to 1.0.0!
        ctx.aorta(["install", "--min-release-age", "7d"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('cooldown-pkg'));", "1.0.0", proj, env)

    def t_reg_p0_5_peer_declaration_order(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p0_5")
        ctx.write_npmrc(proj)
        # aaa-plugin declared BEFORE zzz-host!
        ctx.write_pkg(proj, {
            "name": "reg-p0-5",
            "version": "1.0.0",
            "dependencies": {"aaa-plugin": "^1.0.0", "zzz-host": "^3.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('aaa-plugin').z);", "99", proj, env)

    def t_reg_p1_1_stage_prune_integrity(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p1_1")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p1-1",
            "version": "1.0.0",
            "dependencies": {"wrap-1": "^1.0.0", "wrap-2": "^1.0.0"},
        })
        ctx.aorta(["install", "--node-linker", "gvs"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "console.log(require('wrap-1') + ':' + require('wrap-2'));",
            "1.0.0:2.0.0",
            proj,
            env,
        )
        st1 = ctx.aorta(["store", "status", "--json"], proj, env)
        assert json.loads(st1.stdout)["corruptEntries"] == 0, st1.stdout
        ctx.aorta(["store", "prune"], proj, env)
        st2 = ctx.aorta(["store", "status", "--json"], proj, env)
        assert json.loads(st2.stdout)["corruptEntries"] == 0, f"P1-1: store prune corrupted store: {st2.stdout}"
        ctx.aorta(["verify"], proj, env)

    def t_reg_p1_2_offline_meta_cache(ctx: TestCtx) -> None:
        proj, home, env = ctx.make_sandbox("reg_p1_2")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p1-2",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0"},
        })
        ctx.aorta(["install"], proj, env)
        meta_dir = home / ".aorta" / "cache" / "meta"
        meta_files = list(meta_dir.glob("*.meta")) if meta_dir.exists() else []
        assert len(meta_files) >= 3, f"P1-2: expected cached packuments in {meta_dir}, got {meta_files}"

        # Delete lockfile & node_modules, then install --offline!
        (proj / "pnpm-lock.yaml").unlink()
        shutil.rmtree(proj / "node_modules")
        ctx.aorta(["install", "--offline"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('mid-pkg').sum);", "44", proj, env)

    def t_reg_p1_4_stale_nm_and_bin_shims(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p1_4")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p1-4",
            "version": "1.0.0",
            "dependencies": {"leaf-a": "^1.0.0", "my-cli": "^1.0.0"},
            "devDependencies": {"leaf-b": "^2.0.0"},
        })
        # 1. Isolated install -> switch to GVS -> .pnpm/ must be pruned
        ctx.aorta(["install", "--node-linker", "isolated"], proj, env)
        assert (proj / "node_modules" / ".pnpm").exists()
        ctx.aorta(["install", "--node-linker", "gvs"], proj, env)
        assert not (proj / "node_modules" / ".pnpm").exists(), "P1-4: stale .pnpm/ remained after switching to gvs"

        # 2. --prod install -> devDependency leaf-b must be pruned from node_modules
        ctx.aorta(["install", "--prod"], proj, env)
        assert not (proj / "node_modules" / "leaf-b").exists(), "P1-4: stale devDependency leaf-b remained after --prod"
        assert (proj / "node_modules" / ".bin" / "my-cli").exists()

        # 3. remove my-cli -> .bin/my-cli shim must be pruned!
        ctx.aorta(["remove", "my-cli"], proj, env)
        assert not (proj / "node_modules" / "my-cli").exists()
        assert not (proj / "node_modules" / ".bin" / "my-cli").exists(), "P1-4: dangling .bin/my-cli remained after remove"

    def t_reg_p1_4_gvs_package_json_edit_prune(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p1_4_edit")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p1-4-edit",
            "version": "1.0.0",
            "dependencies": {
                "leaf-a": "^1.0.0",
                "my-cli": "^1.0.0",
                "@acme/greeter": "^1.0.0",
            },
        })
        # 1. Initial install in default scriptless GVS mode
        ctx.aorta(["install"], proj, env)
        nm = proj / "node_modules"
        assert (nm / "leaf-a").exists()
        assert (nm / "my-cli").exists()
        assert (nm / ".bin" / "my-cli").exists()
        assert (nm / "@acme" / "greeter").exists()

        # 2. Directly edit package.json to remove my-cli (with bin) and @acme/greeter (scoped)
        ctx.write_pkg(proj, {
            "name": "reg-p1-4-edit",
            "version": "1.0.0",
            "dependencies": {
                "leaf-a": "^1.0.0",
            },
        })
        ctx.aorta(["install"], proj, env)

        # 3. Verify stale direct packages, empty @scope dir, and stale .bin shim are all pruned!
        assert (nm / "leaf-a").exists()
        assert not (nm / "my-cli").exists() and not (nm / "my-cli").is_symlink(), (
            "P1-4: stale node_modules/my-cli remained after package.json edit + GVS install"
        )
        assert not (nm / ".bin" / "my-cli").exists() and not (nm / ".bin" / "my-cli").is_symlink(), (
            "P1-4: stale node_modules/.bin/my-cli remained after package.json edit + GVS install"
        )
        assert not (nm / "@acme" / "greeter").exists() and not (nm / "@acme" / "greeter").is_symlink(), (
            "P1-4: stale node_modules/@acme/greeter remained after package.json edit + GVS install"
        )
        assert not (nm / "@acme").exists(), "P1-4: empty @acme scope dir remained after pruning"
        ctx.assert_node_and_aorta_eval("console.log(require('leaf-a'));", "42", proj, env)
        ctx.aorta(["verify"], proj, env)

    def t_reg_p1_6_transitive_allowed_scripts_gvs(ctx: TestCtx) -> None:
        proj, _, env = ctx.make_sandbox("reg_p1_6")
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, {
            "name": "reg-p1-6",
            "version": "1.0.0",
            "dependencies": {"parent-of-built": "^1.0.0"},
        })
        ctx.aorta(["install", "--node-linker", "gvs", "--allow-build=built-child"], proj, env)
        ctx.assert_node_and_aorta_eval("console.log(require('parent-of-built').built);", "777", proj, env)

    def t_reg_p1_7_concurrent_installs(ctx: TestCtx) -> None:
        root_shared, home, env = ctx.make_sandbox("reg_p1_7_shared")
        projs = []
        dep_sets = [
            {"mid-pkg": "^1.0.0", "wrap-1": "^1.0.0"},
            {"mid-pkg": "^1.0.0", "wrap-2": "^1.0.0"},
            {"leaf-a": "^1.0.0", "aaa-plugin": "^1.0.0", "zzz-host": "^3.0.0"},
        ]
        for idx, deps in enumerate(dep_sets):
            p = root_shared.parent / f"conc_{idx}"
            p.mkdir(parents=True, exist_ok=True)
            ctx.write_npmrc(p)
            ctx.write_pkg(p, {"name": f"conc-{idx}", "version": "1.0.0", "dependencies": deps})
            projs.append(p)

        procs = [
            subprocess.Popen(
                [ctx.aorta_bin, "install", "--node-linker", "gvs"],
                cwd=str(p),
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            for p in projs
        ]
        for idx, pr in enumerate(procs):
            out, err = pr.communicate(timeout=ctx.timeout)
            assert pr.returncode == 0, f"P1-7: concurrent install {idx} failed (rc={pr.returncode}): {err}"

        ctx.assert_node_and_aorta_eval("console.log(require('mid-pkg').sum + ':' + require('wrap-1'));", "44:1.0.0", projs[0], env)
        ctx.assert_node_and_aorta_eval("console.log(require('mid-pkg').sum + ':' + require('wrap-2'));", "44:2.0.0", projs[1], env)
        ctx.assert_node_and_aorta_eval("console.log(require('aaa-plugin').z);", "99", projs[2], env)
        st = ctx.aorta(["store", "status", "--json"], projs[0], env)
        assert json.loads(st.stdout)["corruptEntries"] == 0, f"P1-7: concurrent installs corrupted store: {st.stdout}"

    def _parse_json_no_dups(text: str):
        def _hook(pairs):
            obj = {}
            for k, v in pairs:
                if k in obj:
                    raise AssertionError(f"Duplicate JSON object key: {k!r}")
                obj[k] = v
            return obj
        return json.loads(text, object_pairs_hook=_hook)

    def _strip_jsonc(text: str) -> str:
        # Remove trailing commas before } or ] (simple test helper for bun.lock)
        import re
        return re.sub(r",(\s*[}\]])", r"\1", text)

    def _make_proj(ctx: TestCtx, label: str, pkg_data: dict) -> tuple[Path, dict[str, str]]:
        proj, _, env = ctx.make_sandbox(label)
        ctx.write_npmrc(proj)
        ctx.write_pkg(proj, pkg_data)
        return proj, env

    def _write_json(path: Path, data: dict) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")

    def t_reg_c1_b1_verify_json_issues(ctx: TestCtx) -> None:
        proj, env = _make_proj(ctx, "reg_c1_b1", {"name": "c1-b1", "version": "1.0.0", "dependencies": {"mid-pkg": "^1.0.0"}})
        ctx.aorta(["install"], proj, env)
        ok_res = ctx.aorta(["verify", "--json"], proj, env)
        ok_data = _parse_json_no_dups(ok_res.stdout)
        assert ok_data["ok"] is True, ok_data
        assert ok_data["issues"] == [], f"B1: clean verify --json must emit 0 issues, got: {ok_data}"

        # Tamper transitive leaf-a file -> verify --json must report ONLY the real defect (no 'ok' entries)
        mid_real = (proj / "node_modules" / "mid-pkg").resolve()
        leaf_a_idx = (mid_real.parent / "leaf-a").resolve() / "index.js"
        orig = leaf_a_idx.read_text(encoding="utf-8")
        try:
            leaf_a_idx.write_text("module.exports = { tampered: true };\n", encoding="utf-8")
            bad_json = ctx.aorta(["verify", "--json"], proj, env, check=False)
            assert bad_json.returncode == 1, bad_json.stdout
            bad_data = _parse_json_no_dups(bad_json.stdout)
            assert bad_data["ok"] is False, bad_data
            assert len(bad_data["issues"]) == 1, f"B1: expected 1 defect, got: {bad_data}"
            assert bad_data["issues"][0]["status"] == "integrity_mismatch", bad_data

            bad_txt = ctx.aorta(["verify"], proj, env, check=False)
            assert bad_txt.returncode == 1
            assert "1 issue(s)" in bad_txt.stderr, bad_txt.stderr
            assert "] ok" not in bad_txt.stderr, bad_txt.stderr
        finally:
            leaf_a_idx.write_text(orig, encoding="utf-8")

    def t_reg_c1_b2_add_prod_dev_preserves_deps(ctx: TestCtx) -> None:
        proj, env = _make_proj(ctx, "reg_c1_b2", {
            "name": "c1-b2",
            "version": "1.0.0",
            "dependencies": {"leaf-a": "1.0.0"},
            "devDependencies": {"leaf-b": "2.0.0"},
        })
        ctx.aorta(["install"], proj, env)

        # `add -D` must save to devDependencies and preserve existing prod dependencies
        ctx.aorta(["add", "-D", "updatable-pkg@1.0.0"], proj, env)
        pj = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "updatable-pkg" in pj["devDependencies"], pj
        assert (proj / "node_modules" / "leaf-a").exists(), "B2: add -D wiped prod dep leaf-a"
        assert (proj / "node_modules" / "leaf-b").exists(), "B2: add -D wiped dev dep leaf-b"
        assert (proj / "node_modules" / "updatable-pkg").exists()

        # `add -P` / `add --save-prod` must save to dependencies and preserve existing devDependencies
        ctx.aorta(["add", "-P", "cooldown-pkg@1.0.0"], proj, env)
        pj = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "cooldown-pkg" in pj["dependencies"], pj
        assert (proj / "node_modules" / "leaf-b").exists(), "B2: add -P wiped dev dep leaf-b"
        assert (proj / "node_modules" / "updatable-pkg").exists(), "B2: add -P wiped dev dep updatable-pkg"
        assert (proj / "node_modules" / "cooldown-pkg").exists()

        # Leading `-D add` must also NOT wipe prod dependencies
        ctx.aorta(["-D", "add", "@acme/greeter@1.0.0"], proj, env)
        pj = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "@acme/greeter" in pj["devDependencies"], pj
        assert (proj / "node_modules" / "leaf-a").exists(), "B2: -D add wiped prod dep leaf-a"
        assert (proj / "node_modules" / "cooldown-pkg").exists(), "B2: -D add wiped prod dep cooldown-pkg"

    def t_reg_c1_b3_remove_workspace_root_guard(ctx: TestCtx) -> None:
        proj, env = _make_proj(ctx, "reg_c1_b3", {
            "name": "ws-root",
            "version": "1.0.0",
            "private": True,
            "dependencies": {"leaf-a": "^1.0.0"},
        })
        (proj / "pnpm-workspace.yaml").write_text("packages:\n  - 'packages/*'\n", encoding="utf-8")
        _write_json(proj / "packages" / "pkg-a" / "package.json", {"name": "@ws/a", "version": "1.0.0"})
        ctx.aorta(["install"], proj, env)

        # remove at workspace root WITHOUT -w must fail and leave root package.json intact
        bad = ctx.aorta(["remove", "leaf-a"], proj, env, check=False)
        assert bad.returncode != 0, f"B3: remove at workspace root without -w should fail"
        assert "ERR_PNPM_REMOVING_FROM_ROOT" in bad.stderr or "-w" in bad.stderr, bad.stderr
        pj = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "leaf-a" in pj.get("dependencies", {}), "B3: failed remove mutated package.json"

        # remove WITH -w succeeds
        ctx.aorta(["remove", "-w", "leaf-a"], proj, env)
        pj2 = json.loads((proj / "package.json").read_text(encoding="utf-8"))
        assert "leaf-a" not in pj2.get("dependencies", {}), pj2

    def t_reg_c1_b4_multi_lockfile_bun_and_dedup(ctx: TestCtx) -> None:
        # 1. bun.lock workspace with relative link:../core AND multi-version phost (1.0.0 + 2.0.0)
        proj, env = _make_proj(ctx, "reg_c1_b4_bun", {
            "name": "bun-mono-root",
            "version": "3.1.4",
            "private": True,
        })
        (proj / "pnpm-workspace.yaml").write_text("packages:\n  - 'packages/*'\n", encoding="utf-8")
        _write_json(proj / "packages" / "core" / "package.json", {
            "name": "@ws/core", "version": "1.0.0", "main": "index.js",
        })
        (proj / "packages" / "core" / "index.js").write_text("module.exports = 'CORE_OK';\n", encoding="utf-8")
        _write_json(proj / "packages" / "app" / "package.json", {
            "name": "@ws/app",
            "version": "1.0.0",
            "dependencies": {
                "@ws/core": "workspace:*",
                "wrap-1": "1.0.0",
                "wrap-2": "1.0.0",
            },
        })
        ctx.aorta(["install", "--lockfile-format", "bun"], proj, env)
        bun_txt = (proj / "bun.lock").read_text(encoding="utf-8")
        bun_data = _parse_json_no_dups(_strip_jsonc(bun_txt))
        assert bun_data["workspaces"][""]["name"] == "bun-mono-root", bun_data["workspaces"]
        assert "@ws/core" in bun_data["packages"], bun_data["packages"]

        # Remove node_modules and reinstall frozen purely from bun.lock -> importer-relative link must work!
        shutil.rmtree(proj / "packages" / "app" / "node_modules", ignore_errors=True)
        shutil.rmtree(proj / "node_modules", ignore_errors=True)
        ctx.aorta(["install", "--frozen-lockfile"], proj, env)
        ctx.assert_node_and_aorta_eval(
            "console.log(require('@ws/core') + ':' + require('wrap-1') + ':' + require('wrap-2'));",
            "CORE_OK:1.0.0:2.0.0",
            proj / "packages" / "app",
            env,
        )

        # 2. package-lock.json preserves real root name/version & zero duplicate JSON keys on multi-version deps
        proj_npm, env_npm = _make_proj(ctx, "reg_c1_b4_npm", {
            "name": "real-npm-app",
            "version": "4.2.0",
            "dependencies": {"wrap-1": "1.0.0", "wrap-2": "1.0.0"},
        })
        ctx.aorta(["install", "--lockfile-format", "npm"], proj_npm, env_npm)
        npm_data = _parse_json_no_dups((proj_npm / "package-lock.json").read_text(encoding="utf-8"))
        assert npm_data["name"] == "real-npm-app" and npm_data["version"] == "4.2.0", npm_data

    def t_reg_c1_b5_why_outdated_filter_and_json_dedup(ctx: TestCtx) -> None:
        proj, env = _make_proj(ctx, "reg_c1_b5", {"name": "b5-root", "version": "1.0.0", "private": True})
        (proj / "pnpm-workspace.yaml").write_text("packages:\n  - 'packages/*'\n", encoding="utf-8")
        _write_json(proj / "packages" / "a" / "package.json", {
            "name": "@ws/a",
            "version": "1.0.0",
            "dependencies": {"updatable-pkg": "1.0.0", "leaf-b": "2.0.0"},
        })
        _write_json(proj / "packages" / "b" / "package.json", {
            "name": "@ws/b",
            "version": "1.0.0",
            "dependencies": {"updatable-pkg": "1.0.0"},
        })
        ctx.aorta(["install"], proj, env)

        # why -F @ws/a only returns packages/a
        why_a = _parse_json_no_dups(ctx.aorta(["why", "updatable-pkg", "-F", "@ws/a", "--json"], proj, env).stdout)
        assert len(why_a) == 1 and why_a[0]["importer"] == "packages/a", why_a

        # why -r returns both packages/a and packages/b
        why_all = _parse_json_no_dups(ctx.aorta(["why", "updatable-pkg", "-r", "--json"], proj, env).stdout)
        assert {c["importer"] for c in why_all} == {"packages/a", "packages/b"}, why_all

        # outdated -F @ws/a scopes to @ws/a only
        out_a_res = ctx.aorta(["outdated", "-F", "@ws/a", "--json"], proj, env, check=False)
        out_a = _parse_json_no_dups(out_a_res.stdout)
        assert "updatable-pkg" in out_a and len(out_a["updatable-pkg"]["dependentPackages"]) == 1, out_a
        assert out_a["updatable-pkg"]["dependentPackages"][0]["importer"] == "packages/a", out_a

        # outdated -r --json emits ZERO duplicate keys even though both packages depend on updatable-pkg
        out_all_res = ctx.aorta(["outdated", "-r", "--json"], proj, env, check=False)
        out_all = _parse_json_no_dups(out_all_res.stdout)
        assert "updatable-pkg" in out_all, out_all
        dep_imps = {d["importer"] for d in out_all["updatable-pkg"]["dependentPackages"]}
        assert dep_imps == {"packages/a", "packages/b"}, out_all

    def t_reg_c1_b6_workspace_concurrency_topo_order(ctx: TestCtx) -> None:
        proj, env = _make_proj(ctx, "reg_c1_b6", {"name": "b6-root", "version": "1.0.0", "private": True})
        (proj / "pnpm-workspace.yaml").write_text("packages:\n  - 'packages/*'\n", encoding="utf-8")
        order_log = proj / "order.log"
        # core sleeps longest, mid sleeps medium, app sleeps 0 -> if run in parallel, app finishes first!
        _write_json(proj / "packages" / "core" / "package.json", {
            "name": "@ws/core",
            "version": "1.0.0",
            "scripts": {"build": f"sleep 0.15 && echo core >> {order_log}"},
        })
        _write_json(proj / "packages" / "mid" / "package.json", {
            "name": "@ws/mid",
            "version": "1.0.0",
            "dependencies": {"@ws/core": "workspace:*"},
            "scripts": {"build": f"sleep 0.05 && echo mid >> {order_log}"},
        })
        _write_json(proj / "packages" / "app" / "package.json", {
            "name": "@ws/app",
            "version": "1.0.0",
            "dependencies": {"@ws/mid": "workspace:*"},
            "scripts": {"build": f"echo app >> {order_log}"},
        })
        ctx.aorta(["-r", "--workspace-concurrency", "3", "run", "build"], proj, env)
        lines = [ln.strip() for ln in order_log.read_text(encoding="utf-8").splitlines() if ln.strip()]
        assert lines == ["core", "mid", "app"], f"B6: --workspace-concurrency violated topo order: {lines}"

    def t_reg_c1_b7_no_cache_hoist_and_peer_rules(ctx: TestCtx) -> None:
        # 1. hoistPattern & publicHoistPattern in pnpm-workspace.yaml
        proj, env = _make_proj(ctx, "reg_c1_b7_hoist", {
            "name": "b7-hoist",
            "version": "1.0.0",
            "dependencies": {"mid-pkg": "^1.0.0"},
        })
        (proj / "pnpm-workspace.yaml").write_text(
            "hoistPattern:\n  - 'leaf-a'\npublicHoistPattern:\n  - 'leaf-b'\n",
            encoding="utf-8",
        )
        ctx.aorta(["install", "--node-linker", "isolated"], proj, env)
        pnpm_nm = proj / "node_modules" / ".pnpm" / "node_modules"
        assert (pnpm_nm / "leaf-a").exists(), "B7: hoistPattern did not hoist leaf-a into .pnpm/node_modules"
        assert not (pnpm_nm / "leaf-b").exists(), "B7: hoistPattern should NOT hoist leaf-b into .pnpm/node_modules"
        assert (proj / "node_modules" / "leaf-b").exists(), "B7: publicHoistPattern did not hoist leaf-b into root node_modules"
        assert not (proj / "node_modules" / "leaf-a").exists(), "B7: leaf-a should not be publicly hoisted"
        mods_yaml = (proj / "node_modules" / ".modules.yaml").read_text(encoding="utf-8")
        assert "leaf-a" in mods_yaml and "publicHoistPattern:" in mods_yaml and "leaf-b" in mods_yaml, mods_yaml

        # 2. --no-cache bypasses both `.ablock` (existing lockfile) and disk metadata cache (fresh HTTP 200, no ETag)
        ablock_dir = Path(env["AORTA_CACHE_DIR"]) / "ablock"
        if ablock_dir.exists():
            for ab in ablock_dir.glob("*.ablock"):
                ab.write_bytes(b"CORRUPT_ABLOCK")
        ctx.aorta(["install", "--no-cache", "--node-linker", "isolated"], proj, env)

        (proj / "pnpm-lock.yaml").unlink()
        ctx.registry.clear_requests()
        ctx.aorta(["install", "--no-cache", "--node-linker", "isolated"], proj, env)
        reqs = [r for r in ctx.registry.get_requests() if r.path == "/mid-pkg"]
        assert len(reqs) >= 1 and reqs[0].status == 200 and reqs[0].if_none_match == "", (
            f"B7: --no-cache did not bypass disk metadata cache: {reqs}"
        )

        # 3. peerDependencyRules.ignoreMissing prevents auto-installing ignored missing peers
        proj_p, env_p = _make_proj(ctx, "reg_c1_b7_peer", {
            "name": "b7-peer",
            "version": "1.0.0",
            "dependencies": {"peer-plugin": "1.0.0"},
            "pnpm": {
                "peerDependencyRules": {
                    "ignoreMissing": ["peer-host"],
                },
            },
        })
        ctx.aorta(["install"], proj_p, env_p)
        lock_txt = (proj_p / "pnpm-lock.yaml").read_text(encoding="utf-8")
        assert "peer-host@" not in lock_txt, f"B7: peerDependencyRules.ignoreMissing still auto-installed peer-host:\n{lock_txt}"

    add("regression", "p0_2_filtered_packument_override", t_reg_p0_2_filtered_packument_override)
    add("regression", "p0_3_verify_transitive_all_linkers", t_reg_p0_3_verify_transitive_all_linkers)
    add("regression", "p0_4_state_security_invalidation", t_reg_p0_4_state_security_invalidation)
    add("regression", "p0_5_peer_declaration_order", t_reg_p0_5_peer_declaration_order)
    add("regression", "p1_1_stage_prune_integrity", t_reg_p1_1_stage_prune_integrity)
    add("regression", "p1_2_offline_meta_cache", t_reg_p1_2_offline_meta_cache)
    add("regression", "p1_4_stale_nm_and_bin_shims", t_reg_p1_4_stale_nm_and_bin_shims)
    add("regression", "p1_4_gvs_package_json_edit_prune", t_reg_p1_4_gvs_package_json_edit_prune)
    add("regression", "p1_6_transitive_allowed_scripts_gvs", t_reg_p1_6_transitive_allowed_scripts_gvs)
    add("regression", "p1_7_concurrent_installs", t_reg_p1_7_concurrent_installs)
    add("regression", "c1_b1_verify_json_issues", t_reg_c1_b1_verify_json_issues)
    add("regression", "c1_b2_add_prod_dev_preserves_deps", t_reg_c1_b2_add_prod_dev_preserves_deps)
    add("regression", "c1_b3_remove_workspace_root_guard", t_reg_c1_b3_remove_workspace_root_guard)
    add("regression", "c1_b4_multi_lockfile_bun_and_dedup", t_reg_c1_b4_multi_lockfile_bun_and_dedup)
    add("regression", "c1_b5_why_outdated_filter_and_json_dedup", t_reg_c1_b5_why_outdated_filter_and_json_dedup)
    add("regression", "c1_b6_workspace_concurrency_topo_order", t_reg_c1_b6_workspace_concurrency_topo_order)
    add("regression", "c1_b7_no_cache_hoist_and_peer_rules", t_reg_c1_b7_no_cache_hoist_and_peer_rules)

    return tests


# ---------------------------------------------------------------------------
# Mock registry self-test (verifies harness without requiring aorta binary)
# ---------------------------------------------------------------------------

def run_self_test() -> int:
    reg = MockRegistry(required_auth_token="tok-selftest")
    populate_standard_mock_registry(reg)
    reg.start()
    try:
        # 1. Health check
        with urllib.request.urlopen(f"{reg.url}/__health", timeout=5) as resp:
            health = json.loads(resp.read().decode("utf-8"))
            assert health["ok"] is True and health["packages"] >= 45, health

        # 2. Full packument has `time` map + ETag 304
        req = urllib.request.Request(f"{reg.url}/cooldown-pkg")
        with urllib.request.urlopen(req, timeout=5) as resp:
            etag = resp.headers["ETag"]
            full = json.loads(resp.read().decode("utf-8"))
            assert "time" in full and "1.0.0" in full["time"] and "1.1.0" in full["time"]

        req304 = urllib.request.Request(f"{reg.url}/cooldown-pkg", headers={"If-None-Match": etag})
        try:
            urllib.request.urlopen(req304, timeout=5)
            raise AssertionError("Expected 304 Not Modified")
        except urllib.error.HTTPError as e:
            assert e.code == 304, f"Expected 304, got {e.code}"

        # 3. Abbreviated packument + scoped URL encoding
        req_abbr = urllib.request.Request(
            f"{reg.url}/@acme%2fgreeter",
            headers={"Accept": "application/vnd.npm.install-v1+json"},
        )
        with urllib.request.urlopen(req_abbr, timeout=5) as resp:
            abbr = json.loads(resp.read().decode("utf-8"))
            assert abbr["name"] == "@acme/greeter" and "time" not in abbr
            tb_url = abbr["versions"]["1.0.0"]["dist"]["tarball"]
            expected_sri = abbr["versions"]["1.0.0"]["dist"]["integrity"]

        with urllib.request.urlopen(tb_url, timeout=5) as resp:
            tb_bytes = resp.read()
        assert sha512_sri(tb_bytes) == expected_sri, "SRI mismatch"

        # 4. Malicious zip-slip tarball really contains ../escape.txt
        slip_tb = reg.packages["zip-slip-pkg"]["1.0.0"].tarball
        with tarfile.open(fileobj=io.BytesIO(slip_tb), mode="r:gz") as tf:
            assert "../escape.txt" in tf.getnames(), tf.getnames()

        # 5. Corrupt SRI really mismatches tarball bytes
        corrupt_pv = reg.packages["corrupt-sri"]["1.0.0"]
        assert sha512_sri(corrupt_pv.tarball) != corrupt_pv.integrity

        # 6. Auth endpoint rejects missing token and accepts matching token
        try:
            urllib.request.urlopen(f"{reg.auth_url}/@authed%2ftoken-pkg", timeout=5)
            raise AssertionError("Expected 401")
        except urllib.error.HTTPError as e:
            assert e.code == 401
        req_auth = urllib.request.Request(
            f"{reg.auth_url}/@authed%2ftoken-pkg",
            headers={"Authorization": "Bearer tok-selftest"},
        )
        with urllib.request.urlopen(req_auth, timeout=5) as resp:
            assert resp.status == 200

        print(f"SELF-TEST PASS: MockRegistry healthy ({len(reg.packages)} packages, SRI, ETag 304, scoped, auth, zip-slip verified)")
        return 0
    finally:
        reg.stop()


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="End-to-end compatibility and security test suite for Aorta PM (stdlib only).",
    )
    parser.add_argument("--binary", default="target/aorta", help="Path to aorta binary (default: target/aorta)")
    parser.add_argument("--offline-only", action="store_true", help="Skip live registry.npmjs.org and live pnpm round-trip tests")
    parser.add_argument("--filter", default="", help="Only run tests whose 'category/name' contains this substring")
    parser.add_argument("--self-test", action="store_true", help="Run mock registry self-test without requiring aorta binary")
    parser.add_argument("--keep-temp", action="store_true", help="Preserve temp directories on exit for debugging")
    parser.add_argument("--verbose", action="store_true", help="Print executed commands and output snippets")
    parser.add_argument("--timeout", type=int, default=60, help="Per-command timeout in seconds (default: 60)")
    parser.add_argument("--json-out", default="", help="Optional path to write JSON test report")
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    aorta_bin = os.path.abspath(args.binary)
    if not (os.path.isfile(aorta_bin) and os.access(aorta_bin, os.X_OK)):
        print(f"error: aorta binary not found or not executable: {aorta_bin}", file=sys.stderr)
        return 2

    node_bin = resolve_tool_binary("node")
    if not node_bin:
        print("error: node binary not found on PATH", file=sys.stderr)
        return 2

    pnpm_bin = None if args.offline_only else resolve_tool_binary("pnpm")

    reg = MockRegistry(required_auth_token="secret-tok-12345")
    populate_standard_mock_registry(reg)
    reg.start()
    base_tmp = Path(tempfile.mkdtemp(prefix="aorta_pm_e2e_"))
    results: list[TestResult] = []
    t_suite_start = time.perf_counter()

    try:
        ctx = TestCtx(
            aorta_bin=aorta_bin,
            node_bin=node_bin,
            pnpm_bin=pnpm_bin,
            registry=reg,
            base_tmp=base_tmp,
            timeout=args.timeout,
            verbose=args.verbose,
        )
        all_tests = build_tests(offline_only=args.offline_only)
        selected = [
            (cat, name, fn)
            for cat, name, fn in all_tests
            if not args.filter or args.filter in f"{cat}/{name}"
        ]
        if not selected:
            print(f"error: no tests matched --filter {args.filter!r}", file=sys.stderr)
            return 2

        print(f"Aorta PM E2E Suite | binary={aorta_bin} | mock={reg.url} | tests={len(selected)} | offline_only={args.offline_only}")
        for cat, name, fn in selected:
            t0 = time.perf_counter()
            try:
                fn(ctx)
                ms = (time.perf_counter() - t0) * 1000.0
                results.append(TestResult(cat, name, "PASS", ms))
                print(f"  PASS  {cat}/{name:<42s} {ms:7.1f} ms")
            except _SkipTest as sk:
                ms = (time.perf_counter() - t0) * 1000.0
                results.append(TestResult(cat, name, "SKIP", ms, str(sk)))
                print(f"  SKIP  {cat}/{name:<42s} {ms:7.1f} ms  ({sk})")
            except Exception as exc:
                ms = (time.perf_counter() - t0) * 1000.0
                results.append(TestResult(cat, name, "FAIL", ms, str(exc)))
                print(f"  FAIL  {cat}/{name:<42s} {ms:7.1f} ms")
                print(f"        {exc}")
    finally:
        reg.stop()
        if args.keep_temp:
            print(f"kept temp dir: {base_tmp}")
        else:
            shutil.rmtree(base_tmp, ignore_errors=True)

    total_ms = (time.perf_counter() - t_suite_start) * 1000.0
    n_pass = sum(1 for r in results if r.status == "PASS")
    n_fail = sum(1 for r in results if r.status == "FAIL")
    n_skip = sum(1 for r in results if r.status == "SKIP")
    print(f"\nSummary: {n_pass} passed, {n_fail} failed, {n_skip} skipped in {total_ms:.1f} ms")

    if args.json_out:
        out_path = Path(args.json_out)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(
            json.dumps(
                {
                    "binary": aorta_bin,
                    "offline_only": args.offline_only,
                    "total_ms": round(total_ms, 2),
                    "passed": n_pass,
                    "failed": n_fail,
                    "skipped": n_skip,
                    "results": [
                        {
                            "category": r.category,
                            "name": r.name,
                            "status": r.status,
                            "elapsed_ms": round(r.elapsed_ms, 2),
                            "message": r.message,
                        }
                        for r in results
                    ],
                },
                indent=2,
            ) + "\n",
            encoding="utf-8",
        )

    return 1 if n_fail > 0 else 0


if __name__ == "__main__":
    sys.exit(main())
