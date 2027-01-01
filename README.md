<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/aorta-logo-dark.svg" />
    <source media="(prefers-color-scheme: light)" srcset="assets/aorta-logo-light.svg" />
    <img src="assets/aorta-logo-light.svg" alt="Aorta" width="220" />
  </picture>
</p>

<h1 align="center">JavaScript pumped through Blood.</h1>

<p align="center">
  <strong>One 16 MB binary for JS, TypeScript, Wasm, and packages. 5.67 ms cold start and 5.1x less RAM than Node.</strong>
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

Aorta (`aorta`) runs JavaScript, TypeScript, WebAssembly, Node.js apps, and package installs from a single 16 MB native binary written in pure [Blood](https://blood-lang.org). Direct-native `v0.4.0` boots in `5.67 ms` (`5.53 MB` RSS), compiles hot JS to native ARM64 and x86_64 machine code (plus an ARM64 WebAssembly JIT), and ships a built-in package manager that reads `pnpm`, `bun`, and `npm` lockfiles, writes plain-text `aorta.lock`, migrates repos via `aorta migrate`, and forces child `node` scripts onto Aorta with `--aorta`.

## Verified numbers

### Direct-native v0.4.0 public OSS benchmarks (Apple M1, 16 GB, macOS 27.2.1)

Measured with the direct native Mach-O binary (`@spiritledsoftware/aorta-darwin-arm64@0.4.0`, zero npm JS-wrapper overhead) against `bun 1.5.0` and `node v26.15.1` via `/usr/bin/time -l` (median of 5 for cold startup, `effect@4.2.2`, and `express@5.3.0`, median of 3 for streaming `node:zlib`, `node:crypto`, and `aorta install`).

| Workload | Aorta 0.4.0 (native) | Bun 1.5.0 | Node v26.15.1 | vs Bun | vs Node |
| :--- | ---: | ---: | ---: | :--- | :--- |
| Cold startup (`-e '1+1'`, median of 5) | **5.67 ms / 5.53 MB** | 13.03 ms / 9.14 MB | 36.27 ms / 48.91 MB | **2.3x faster**, 1.7x less RSS | **6.4x faster**, 8.8x less RSS |
| `effect@4.2.2` ESM barrel (`import { Effect, pipe }`) | **31.3 ms / 23.6 MB** | 75.1 ms / 45.2 MB | 183.3 ms / 107.0 MB | **2.4x faster**, 1.9x less RSS | **5.9x faster**, 4.5x less RSS |
| `express@5.3.0` cold start | **60.2 ms / 16.8 MB** | 65.4 ms / 17.3 MB | 106.7 ms / 29.2 MB | **1.1x faster** | **1.8x faster**, 1.7x less RSS |
| `node:zlib` 1 MB multi-chunk gunzip | **12.0 ms / 13.2 MB** | 26.8 ms / 27.1 MB | 47.4 ms / 61.7 MB | **2.2x faster**, 9.7x JIT win | **4.0x faster**, 4.7x less RSS |
| `node:crypto` AES-256-CBC + HMAC (2 MB) | **23.7 ms / 20.3 MB** | 21.0 ms / 24.0 MB | 41.1 ms / 65.2 MB | 0.89x (1.2x less RSS) | **1.7x faster**, 3.2x less RSS |
| Astro 7 + Starlight `aorta install --frozen-lockfile` (550 pkgs) | **11.3 ms / 7.0 MB** | n/a | n/a | Built-in | Built-in |

- **v0.2.1 to v0.4.0 gains.** `effect@4.2.2` ESM barrel imports run **2.4x faster than Bun** and **5.9x faster than Node** (`31.3 ms / 23.6 MB`), `marked` (287 KB Markdown) dropped **13.7x in RSS** (`696.2 MB` to `50.9 MB`) and ran **2.7x faster** (`884.4 ms` to `328.2 ms`), and `ts.transpileModule` moved from a `>60s` timeout to `3.93 s` (`3934.9 ms`).
- **Known gaps tracked for Round 2 JIT.** Polymorphic compiler, formatter, parser, and validator workloads (`tsc`, `prettier`, `ts.transpileModule`, `zod`, `acorn`, `marked`, `hono`) remain faster on V8 and JSC today, and `ajv` hits a tracked JIT stack-overflow bug (passing with `--no-jit` in `327.9 ms / 31.5 MB`). Full public OSS and 16 micro-probe tables live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/).

### Core runtime, memory, and server ledger (Waves 20-22, commit `a6540ec`)

- **Core 10-suite Node geomean.** `5.12x` faster than Node.js `v26.15.1` (`10/10`) and `2.14x` faster than Bun `1.5.0` (`10/10`), plus `2.79x` faster than JSCore on compute, `32/33` script wins vs Bun and `33/33` vs Node in the 36-benchmark release suite, and `124,669 req/s` sustained `node:http` at `11.5 MB` RSS.
- **Memory.** `5.12x` geomean less peak RAM than Node (`1.73 MB` minimal startup RSS vs Node at `12.96 MB`, `4.78x` less RAM than JSCore), winning `36/36` memory benchmarks against both Bun (`3.66x` less) and Node (`5.56x` less), including Express 5.3.0 (`16.8 MB` cold vs Bun at `17.3 MB`, `39.4 MB` sustained RSS vs Bun at `90.6 MB`).
- **Compliance.** `6,360 / 6,360` (`100%`) passing across all 3 upstream V8 `mjsunit` suites and all 25 official Node.js test suites (`0` failures, `0` crashes, `0` timeouts), plus `769` pure-Blood unit tests.
- **Binary size.** One `16 MB` native binary (`15.25 MiB`) written in pure [Blood](https://blood-lang.org) (`v0.0.28`, plus 39 lines of C in `csrc/jit_mem.c` and `csrc/proc_exit.c`; `MAP_JIT`/W^X lives in pure-Blood `src/jit_os.blood`).

Full benchmark methodology, per-suite memory and retired-instruction tables, and all 28 compliance suites live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/) and [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/).

## What's inside

- **Native TypeScript with no build step.** Run `.ts`, `.mts`, `.cts`, and `.tsx` directly through a line-preserving type stripper covering interfaces, generics, enums, parameter properties, `as`, and `satisfies`.
- **Drop-in Node.js and Web APIs.** Includes `http`, `https`, `net`, `fs` (sync, async, and promises), `stream`, `crypto`, `zlib`, `child_process`, OS-threaded `worker_threads`, ESM and CJS loaders with `require(esm)`, `fetch`, global `WebSocket`, and `Intl`.
- **Built-in TLS 1.3 and X.509.** Pure-Blood TLS 1.3 client and server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) with OS root CA verification, so `node:tls`, `node:https`, and `fetch('https://...')` work without OpenSSL.
- **WebAssembly 1.0 MVP and ARM64 JIT.** Full `WebAssembly` support (plus `v128.const`, bulk memory, sign-extension, and saturating truncation) with bidirectional JS host imports, JS-String Builtins, `SharedArrayBuffer` shared memory, and a pure-Blood ARM64 Wasm JIT (`2.46x` faster than Bun on Wasm exec).
- **Built-in pure-Blood package manager.** Runs `aorta install`, `add`, `remove`, `run`, `exec`, `dlx`, `verify`, and `migrate` directly from the same binary, reading `pnpm`, `bun`, and `npm` lockfiles, writing plain-text `aorta.lock`, linking from a global virtual store, and supporting `--aorta` (like `bun --bun`). See [docs/pm-architecture.md](docs/pm-architecture.md).
- **Native ARM64 and x86_64 JavaScript JIT.** Compiles hot functions and loops to native ARM64 (macOS, Linux) and x86_64 (Linux, macOS SysV, Windows x64) machine code and falls back cleanly to the register VM when types change.

See [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/) for engine internals, memory management, and module structure.

## Quick start

Prebuilt binaries ship for Apple Silicon macOS (`arm64`), Linux (`x86_64`, `arm64`), and Windows (`x86_64`).

### Install

**curl (macOS and Linux)**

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

**npm and npx**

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
aorta migrate
aorta add react
aorta add -D typescript
aorta --aorta run build
aorta verify --json
```

Aorta reads `pnpm-lock.yaml`, `bun.lock`, and `package-lock.json` directly, writes plain-text `aorta.lock`, and migrates existing repos with `aorta migrate`. Pass `--aorta` (like `bun --bun`) to force child scripts onto Aorta, or symlink `aorta` as `pnpm` or `pnpx`. Key package manager flags include `--node-linker`, `--frozen-lockfile`, `--no-cache`, `--min-release-age`, `--allow-build`, and `--allow-scripts`. See [CLI reference](https://aorta.spiritledsoftware.com/docs/cli-reference/) and [docs/pm-architecture.md](docs/pm-architecture.md) for all supported flags.

### Build from source

Requires [Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.28) `v0.0.28`, `clang`, and `lld` on Apple Silicon macOS (`arm64`) or Linux (`x86_64`, `arm64`).

```sh
git clone https://github.com/spiritledsoftware/aorta.git
cd aorta
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta
./target/aorta tools/prod_smoke.ts
blood test
python3 tools/bench_release.py --runs 5
```

See [Getting started](https://aorta.spiritledsoftware.com/docs/getting-started/) for contributor setup, build flags, and benchmark notes.

## Project

- [CONTRIBUTING.md](CONTRIBUTING.md) covers local setup, test commands, and pull request conventions.
- [SECURITY.md](SECURITY.md) explains how to report vulnerabilities privately.
- [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) sets community participation standards.
- Aorta is released under the [MIT License](LICENSE).
