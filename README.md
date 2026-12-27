<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/aorta-logo-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="assets/aorta-logo-light.svg" />
    <img src="assets/aorta-logo-light.svg" alt="Aorta" width="220" />
  </picture>
</p>

<h1 align="center">JavaScript pumped through Blood.</h1>

<p align="center">
  <strong>One 16 MB binary for JS, TypeScript, and Wasm. 5.12x faster and 5.12x less RAM than Node.</strong>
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

Aorta (`aorta`) runs JavaScript, TypeScript, WebAssembly, and Node.js apps from a single 16 MB native binary written in pure [Blood](https://blood-lang.org). It boots in 4.9ms, uses a fraction of the RAM of Node and Bun, and compiles hot JS straight to native ARM64 and x86_64 machine code (plus an ARM64 WebAssembly JIT).

## Verified numbers

Measured on Apple M1 (8-core, 16 GB RAM, macOS 27.2.1) at commit `a6540ec` against direct binaries for Bun `1.5.0` and Node.js `v26.15.1`.

- **Startup latency:** `4.9ms` (`4.88 ms`) vs Bun `12.4ms` (`2.54x`) vs Node `34.6ms` (`7.09x`) on Apple Silicon (5-run median, direct binaries).
- **Throughput:** `5.12x` geomean faster than Node.js `v26.15.1` (`10/10`) and `2.14x` faster than Bun `1.5.0` (`10/10`) across the 10-suite Node benchmark (`2.79x` faster than JSCore on compute, `32/33` script wins vs Bun and `33/33` vs Node in the 36-benchmark showcase, and `124,669 req/s` sustained `node:http` at `11.5 MB` RSS).
- **Memory:** `5.12x` geomean less peak RAM than Node (`1.73 MB` startup RSS vs Node's `12.96 MB`, `4.78x` less RAM than JSCore), winning `36/36` memory benchmarks against both Bun (`3.66x` less) and Node (`5.56x` less), including Express 5.3.0 (`16.8 MB` cold vs Bun's `17.3 MB`, `39.4 MB` sustained RSS vs Bun's `90.6 MB`).
- **Compliance:** `6,360 / 6,360` (`100%`) passing across all 3 upstream V8 `mjsunit` suites and all 25 official Node.js test suites (`0` failures, `0` crashes, `0` timeouts), plus `283` pure-Blood unit tests.
- **Footprint:** One `16 MB` native binary (`15.25 MiB`) written in pure [Blood](https://blood-lang.org) (`v0.0.23`, plus a 108-line `MAP_JIT` C trampoline).
- **Package manager:** `5-7 ms` warm installs, `3.7 ms` no-op installs, and `5.8 ms` `run` dispatch from the same pure-Blood binary, winning `16/16` package manager benchmarks. See [docs/pm-architecture.md](docs/pm-architecture.md).

### Apple Silicon highlights (5-run median, direct binaries)

| Benchmark | Aorta | Bun 1.5 | Node v26 | vs Bun | vs Node |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `01_startup.js` | 4.88 ms | 12.38 ms | 34.61 ms | **2.54x** | **7.09x** |
| `03_buffer_ops.js` | 9.56 ms | 18.23 ms | 46.74 ms | **1.91x** | **4.89x** |
| `06_zlib_gzip.js` | 6.35 ms | 17.99 ms | 57.42 ms | **2.83x** | **9.04x** |
| `08_events_emit.js` | 5.38 ms | 21.05 ms | 52.01 ms | **3.91x** | **9.66x** |
| `10_http_loopback.js` | 19.70 ms | 49.59 ms | 69.63 ms | **2.52x** | **3.53x** |
| **10-bench geomean** | | | | **2.14x** (10/10) | **5.12x** (10/10) |

Full benchmark methodology, per-suite memory and retired-instruction tables, and all 28 compliance suites live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/) and [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/).

## What's inside

- **Native TypeScript without a build step.** Run `.ts`, `.mts`, `.cts`, and `.tsx` directly with a line-preserving type stripper that handles interfaces, generics, enums, parameter properties, `as`, and `satisfies`.
- **Drop-in Node.js and Web APIs.** Ships with `http`, `https`, `net`, `fs` (sync, async, and promises), `stream`, `crypto`, `zlib`, `child_process`, OS-threaded `worker_threads`, ESM and CJS loaders with `require(esm)`, `fetch`, global `WebSocket`, and `Intl`.
- **Built-in TLS 1.3 and X.509.** Pure-Blood TLS 1.3 client and server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) with OS root CA verification, so `node:tls`, `node:https`, and `fetch('https://...')` work without OpenSSL.
- **WebAssembly 1.0 MVP, SIMD, and ARM64 JIT.** Full `WebAssembly` support with bidirectional JS host imports, JS-String Builtins, `SharedArrayBuffer` shared memory, and a pure-Blood ARM64 Wasm JIT (`2.46x` faster than Bun on Wasm exec).
- **Built-in pure-Blood package manager.** Drop-in `pnpm` replacement built right into the binary (`aorta install`, `add`, `remove`, `run`, `exec`, `dlx`, `verify`, plus `pnpm` and `pnpx` symlink dispatch) with zero C/FFI additions and a global virtual store. See [docs/pm-architecture.md](docs/pm-architecture.md).
- **Native ARM64 & x86_64 JavaScript JIT.** Compiles hot functions and loops straight to native ARM64 (macOS/Linux) and x86_64 (Linux/macOS SysV & Windows x64) machine code and falls back cleanly to the register VM whenever types change.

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
aorta -e "console.log('hello from aorta')"
aorta app.ts
aorta install --frozen-lockfile
aorta add react
aorta add -D typescript
aorta run build
aorta verify --json
```

Symlink `aorta` as `pnpm` or `pnpx` for drop-in usage. Key package manager flags include `--node-linker`, `--frozen-lockfile`, `--no-cache`, `--min-release-age`, `--allow-build`, and `--allow-scripts`. See [CLI Reference](https://aorta.spiritledsoftware.com/docs/cli-reference/) and [docs/pm-architecture.md](docs/pm-architecture.md) for all supported flags.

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
