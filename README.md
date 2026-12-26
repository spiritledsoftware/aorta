<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/aorta-logo-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="assets/aorta-logo-light.svg" />
    <img src="assets/aorta-logo-light.svg" alt="Aorta" width="220" />
  </picture>
</p>

<h1 align="center">JavaScript pumped through Blood.</h1>

<p align="center">
  <strong>One 14 MB binary for JS, TypeScript, and Wasm. 4.6x less RAM than Node.</strong>
</p>

<p align="center">
  <a href="https://aorta.spiritledsoftware.com"><strong>Website</strong></a> ·
  <a href="https://aorta.spiritledsoftware.com/docs/"><strong>Docs</strong></a> ·
  <a href="https://aorta.spiritledsoftware.com/docs/benchmarks/"><strong>Benchmarks</strong></a> ·
  <a href="https://aorta.spiritledsoftware.com/docs/architecture/"><strong>Architecture</strong></a>
</p>

<p align="center">
  <a href="https://github.com/spiritledsoftware/aorta/actions/workflows/ci.yml"><img src="https://github.com/spiritledsoftware/aorta/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-blue.svg" alt="License: MIT" /></a>
</p>

Aorta (`aorta`) runs JavaScript, TypeScript, WebAssembly, and Node.js workloads from a single native binary built in pure [Blood](https://blood-lang.org). It pairs a 64-bit NaN-boxed register VM, hidden classes, and an adaptive mark-sweep GC with a pure-Blood ARM64 JIT compiler.

## Verified numbers

- **Startup latency:** `3.8ms` vs Bun `11.9ms` (`3.13x`) vs Node `35.7ms` (`9.40x`) on Apple Silicon (5-run median, direct binaries).
- **Throughput:** `3.95x` geomean faster than Node.js `v26.15.1` and `1.66x` faster than Bun `1.5.0` across 10 Node benchmarks (`2.77x` faster than JSCore on compute).
- **Memory:** `4.65x` geomean less peak RAM than Node (`1.80 MB` startup RSS vs Node's `12.92 MB`, and `4.62x` less RAM than JSCore).
- **Compliance:** `6,360 / 6,360` (`100%`) passing across all 3 upstream V8 `mjsunit` suites and all 25 official Node.js test suites (`0` failures, `0` crashes, `0` timeouts), plus `272 / 272` pure-Blood unit tests.
- **Footprint:** One `14 MB` native binary written in 100% pure [Blood](https://blood-lang.org) (`v0.0.23`, plus a 108-line `MAP_JIT` C trampoline).

### Apple Silicon highlights (5-run median, direct binaries)

| Benchmark | Aorta | Bun 1.5 | Node v26 | vs Bun | vs Node |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `01_startup.js` | 3.80 ms | 11.91 ms | 35.72 ms | **3.13x** | **9.40x** |
| `06_zlib_gzip.js` | 6.94 ms | 17.51 ms | 46.18 ms | **2.53x** | **6.66x** |
| `08_events_emit.js` | 5.58 ms | 20.79 ms | 64.73 ms | **3.73x** | **11.60x** |
| `09_json_buffer.js` | 9.71 ms | 17.45 ms | 48.39 ms | **1.80x** | **4.98x** |
| `10_http_loopback.js` | 43.82 ms | 52.48 ms | 69.88 ms | **1.20x** | **1.59x** |
| **10-bench geomean** | | | | **1.66x** | **3.95x** |

Full benchmark methodology, per-suite memory and retired-instruction tables, and all 28 compliance suites live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/) and [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/).

## What's inside

- **Native TypeScript with zero build step.** Runs `.ts`, `.mts`, `.cts`, and `.tsx` directly through a line-preserving pure-Blood type stripper that handles interfaces, generics, enums, parameter properties, `as`, and `satisfies`.
- **Drop-in Node.js and Web APIs.** Implements `http`, `https`, `net`, `fs` (sync, async, and promises), `stream`, `crypto`, `zlib`, `child_process`, real OS-threaded `worker_threads`, ESM and CJS loaders with `require(esm)`, `fetch`, global RFC 6455 `WebSocket`, and ECMA-402 `Intl`.
- **Pure-Blood TLS 1.3 and X.509.** RFC 8446 TLS 1.3 client and server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) with DER/PEM certificate verification against OS root CAs, so `node:tls`, `node:https`, and `fetch('https://...')` work without OpenSSL.
- **Pure-Blood WebAssembly 1.0 MVP and SIMD.** Full `WebAssembly` engine with bidirectional JS host imports, JS-String Builtins, and `SharedArrayBuffer`-backed shared linear memory.
- **Pure-Blood ARM64 JIT and OSR compiler.** Compiles hot functions and loops straight to AArch64 machine code with NEON 2D vectorization, unrolled integer kernels, and guarded `EventEmitter.emit` inlining. Any type guard miss deoptimizes cleanly back to the register VM.

See [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/) for engine internals, memory management, and module structure.

## Quick start

Prebuilt binaries ship for Apple Silicon macOS (`arm64`), Linux (`x86_64`, `arm64`), and Windows (`x86_64`).

### Install

**curl (macOS / Linux)**

```sh
curl -fsSL https://aorta.spiritledsoftware.com/install.sh | sh
```

**PowerShell (Windows)**

```powershell
irm https://aorta.spiritledsoftware.com/install.ps1 | iex
```

**Homebrew**

```sh
brew install spiritledsoftware/tap/aorta
```

**npm / npx**

```sh
npm install -g @spiritledsoftware/aorta
# or run directly
npx @spiritledsoftware/aorta -e "console.log('hello from aorta')"
```

### Run it

```sh
aorta --version
aorta -e "console.log((21 as number) * 2)"
aorta app.ts
```

See [CLI Reference](https://aorta.spiritledsoftware.com/docs/cli-reference/) for supported flags.

### Build from source

Requires [Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.23) `v0.0.23`, `clang`, and `lld` on Apple Silicon macOS (`arm64`) or Linux (`x86_64`, `arm64`).

```sh
git clone https://github.com/spiritledsoftware/aorta.git
cd aorta
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta
./target/aorta tools/prod_smoke.ts
blood test
python3 tools/bench_release.py --runs 5
```

See [Getting Started](https://aorta.spiritledsoftware.com/docs/getting-started/) for full contributor setup, build flags, and benchmark notes.

## Project

- **Contributing:** Setup, test commands, and pull request conventions in [CONTRIBUTING.md](CONTRIBUTING.md).
- **Security:** Report vulnerabilities privately through [SECURITY.md](SECURITY.md).
- **Community:** Participation standards in [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
- **License:** Aorta is released under the [MIT License](LICENSE).
