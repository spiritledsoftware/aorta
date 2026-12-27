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

Aorta (`aorta`) runs JavaScript, TypeScript, WebAssembly, Node.js apps, and package installs from a single 16 MB native binary written in pure [Blood](https://blood-lang.org). Direct-native `v0.4.0` boots in `5.67 ms` (`5.53 MB` RSS), compiles hot JS straight to native ARM64 and x86_64 machine code (plus an ARM64 WebAssembly JIT), and ships a built-in package manager with drop-in `pnpm`/`bun`/`npm` lockfile support, plain-text `aorta.lock`, `aorta migrate`, and the `--aorta` force-runtime flag.

## Verified numbers

### Direct-native v0.4.0 real-world benchmarks (Apple M1, 16 GB, macOS 27.2.1)

Measured using the direct native Mach-O binary (`@spiritledsoftware/aorta-darwin-arm64@0.4.0`, zero npm JS-wrapper overhead) against `bun 1.5.0` and `node v26.15.1` (median of 3 via `/usr/bin/time -l`, median of 5 for cold startup).

| Workload | Aorta 0.4.0 (native) | Bun 1.5.0 | Node v26.15.1 | vs Bun | vs Node |
| :--- | ---: | ---: | ---: | :--- | :--- |
| Cold startup (`-e '1+1'`, med of 5) | **5.67 ms / 5.53 MB** | 13.03 ms / 9.14 MB | 36.27 ms / 48.91 MB | **2.3x faster**, 1.7x less RSS | **6.4x faster**, 8.8x less RSS |
| `skills` check-refs (real TS CLI) | **12.7 ms / 12.8 MB** | 24.0 ms / 22.2 MB | 67.1 ms / 75.5 MB | **1.9x faster**, 1.7x less RSS | **5.3x faster**, 5.9x less RSS |
| `agent-evals` lint (real TS CLI) | **15.0 ms / 16.1 MB** | 16.9 ms / 18.2 MB | 66.8 ms / 82.5 MB | **1.1x faster**, 1.1x less RSS | **4.5x faster**, 5.1x less RSS |
| `zlib` 1 MB multi-chunk stream | **12.0 ms / 13.2 MB** | 26.8 ms / 27.1 MB | 47.4 ms / 61.7 MB | **2.2x faster**, 9.7x JIT win | **4.0x faster**, 4.7x less RSS |
| `crypto` AES-256-CBC + HMAC (2 MB) | **23.7 ms / 20.3 MB** | 21.0 ms / 24.0 MB | 41.1 ms / 65.2 MB | 0.89x (1.2x less RSS) | **1.7x faster**, 3.2x less RSS |
| `15_crypto_aes_hmac` (micro) | **11.1 ms / 19.0 MB** | 19.9 ms / 21.2 MB | 44.3 ms / 61.6 MB | **1.8x faster** | **4.0x faster**, 3.2x less RSS |
| `aorta install --frozen-lockfile` (`site/`) | **11.3 ms / 7.0 MB** | n/a | n/a | Warm PM (`aorta.lock`) | Warm PM (`aorta.lock`) |

- **v0.2.1 to v0.4.0 breakthroughs:** `marked` (287 KB Markdown) dropped **13.7x in RSS** (`696.2 MB -> 50.9 MB`) and ran **2.7x faster** (`884.4 ms -> 328.2 ms`), `ts.transpileModule` moved from a `>60s` timeout to `3.93 s` (`3934.9 ms`), and `tsc --noEmit` ran **28% faster** (`36.3 s -> 26.2 s`).
- **Honest gaps tracked for Round 2 JIT:** Multi-second polymorphic compiler workloads (`tsc`, `prettier`, `ts.transpileModule`) remain faster on V8/JSC today, and `rw09_ajv_validate` hits a tracked JIT stack-overflow bug (passing with `--no-jit` in `327.9 ms / 31.5 MB`). Full 14-project (`rw01` to `rw14`) and 16 micro-probe tables live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/).

### Core runtime, memory & server ledger (Waves 20-22, commit `a6540ec`)

- **Core 10-suite Node geomean:** `5.12x` faster than Node.js `v26.15.1` (`10/10`) and `2.14x` faster than Bun `1.5.0` (`10/10`), plus `2.79x` faster than JSCore on compute, `32/33` script wins vs Bun and `33/33` vs Node in the 36-benchmark showcase, and `124,669 req/s` sustained `node:http` at `11.5 MB` RSS.
- **Memory:** `5.12x` geomean less peak RAM than Node (`1.73 MB` minimal startup RSS vs Node's `12.96 MB`, `4.78x` less RAM than JSCore), winning `36/36` memory benchmarks against both Bun (`3.66x` less) and Node (`5.56x` less), including Express 5.3.0 (`16.8 MB` cold vs Bun's `17.3 MB`, `39.4 MB` sustained RSS vs Bun's `90.6 MB`).
- **Compliance:** `6,360 / 6,360` (`100%`) passing across all 3 upstream V8 `mjsunit` suites and all 25 official Node.js test suites (`0` failures, `0` crashes, `0` timeouts), plus `283` pure-Blood unit tests.
- **Footprint:** One `16 MB` native binary (`15.25 MiB`) written in pure [Blood](https://blood-lang.org) (`v0.0.23`, plus a 108-line `MAP_JIT` C trampoline).

Full benchmark methodology, per-suite memory and retired-instruction tables, and all 28 compliance suites live in [Benchmarks](https://aorta.spiritledsoftware.com/docs/benchmarks/) and [Architecture](https://aorta.spiritledsoftware.com/docs/architecture/).

## What's inside

- **Native TypeScript without a build step.** Run `.ts`, `.mts`, `.cts`, and `.tsx` directly with a line-preserving type stripper that handles interfaces, generics, enums, parameter properties, `as`, and `satisfies`.
- **Drop-in Node.js and Web APIs.** Ships with `http`, `https`, `net`, `fs` (sync, async, and promises), `stream`, `crypto`, `zlib`, `child_process`, OS-threaded `worker_threads`, ESM and CJS loaders with `require(esm)`, `fetch`, global `WebSocket`, and `Intl`.
- **Built-in TLS 1.3 and X.509.** Pure-Blood TLS 1.3 client and server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) with OS root CA verification, so `node:tls`, `node:https`, and `fetch('https://...')` work without OpenSSL.
- **WebAssembly 1.0 MVP, SIMD, and ARM64 JIT.** Full `WebAssembly` support with bidirectional JS host imports, JS-String Builtins, `SharedArrayBuffer` shared memory, and a pure-Blood ARM64 Wasm JIT (`2.46x` faster than Bun on Wasm exec).
- **Built-in pure-Blood package manager.** Drop-in package manager built right into the binary (`aorta install`, `add`, `remove`, `run`, `exec`, `dlx`, `verify`, `migrate`) with drop-in `pnpm`/`bun`/`npm` lockfile support, plain-text `aorta.lock`, the `--aorta` force-runtime flag (like `bun --bun`), and a global virtual store. See [docs/pm-architecture.md](docs/pm-architecture.md).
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
aorta migrate
aorta add react
aorta add -D typescript
aorta --aorta run build
aorta verify --json
```

Drop-in lockfile support reads `pnpm-lock.yaml`, `bun.lock`, and `package-lock.json` directly, writes plain-text `aorta.lock`, and migrates existing repos with `aorta migrate`. Pass `--aorta` (like `bun --bun`) to force child scripts onto Aorta, or symlink `aorta` as `pnpm` or `pnpx`. Key package manager flags include `--node-linker`, `--frozen-lockfile`, `--no-cache`, `--min-release-age`, `--allow-build`, and `--allow-scripts`. See [CLI Reference](https://aorta.spiritledsoftware.com/docs/cli-reference/) and [docs/pm-architecture.md](docs/pm-architecture.md) for all supported flags.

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
