---
title: Aorta overview
description: One 16 MB binary for JavaScript, TypeScript, WebAssembly, Node.js APIs, and package management written in pure Blood.
---

Aorta (`aorta`) runs JavaScript, TypeScript, WebAssembly, Node.js applications, and package installs from a single 16 MB native binary (`15.99 MB` / `15.25 MiB`) written in pure [Blood](https://blood-lang.org) (`v0.0.28`). It ships with no external JavaScript engine, TLS library, or ICU bundle.

## What ships in the binary

- **64-bit NaN-boxed VM and GC.** Register-based bytecode VM (`src/vm.blood`), hidden classes (`Shape`), global, prototype-holder, missing-property, and native-getter inline caches, suspendable `async`/`await`, `for await`, generators, Top-Level `await`, and an adaptive mark-sweep GC with ephemeral string and `ArrayBuffer` byte-budget reclamation.
- **Pure-Blood ARM64 and x86_64 JS JIT + OSR.** Baseline and optimizing compilers (`src/jit_baseline_arm64.blood`, `src/jit_baseline_x86_64.blood`, `src/jit_opt_arm64.blood`, `src/jit_opt_x86_64.blood`, with shared `src/jit_opt.blood`) covering JS compute, pure-i32 self-recursion fast entry, loop-header and loop-slice OSR, SSE2 kernels on x86_64 (System V AMD64 and Windows x64 ABIs), and clean deoptimization back to the VM.
- **Built-in package manager.** Native dependency management (`aorta install`, `add`, `remove`, `run`, `exec`, `dlx`, `verify`, `migrate`) reading `pnpm`, `bun`, and `npm` lockfiles directly, writing plain-text `aorta.lock` files, migrating repos with `aorta migrate`, and forcing child `node` scripts onto Aorta with `--aorta` (like `bun --bun`).
- **Native TypeScript execution.** Line-preserving pure-Blood type-stripper (`src/ts_strip.blood`) for `.ts`, `.mts`, `.cts`, and `.tsx`.
- **WebAssembly 1.0 MVP and ARM64 Wasm JIT.** Pure-Blood engine (`src/wasm_engine.blood`, `src/wasm_js.blood`) with ARM64 JIT compilation, bidirectional JS host imports, `SharedArrayBuffer` shared memories, JS-String Builtins, and direct `.wasm` ESM entrypoints.
- **Pure-Blood TLS 1.3 and Node.js runtime.** RFC 8446 TLS 1.3 client and server plus X.509 verification (`src/tls13.blood`), persistent-poller HTTP/1.1 keep-alive server (`124,669 req/s` at `11.5 MB` RSS), OS-threaded `worker_threads.Worker`, global RFC 6455 `WebSocket`, `fetch`, ECMA-402 `Intl`, and modular `node:*` built-ins.

## Verified test status

| Test corpus | Result | Notes |
| :--- | ---: | :--- |
| Upstream V8 `mjsunit` (`standard`, `es`, `core`) | **3,856 / 3,856** | 3 / 3 suites at 100.0%, zero crashes or timeouts |
| Official Node.js suites (`test/parallel`, `test/es-module`) | **2,504 / 2,504** | 25 / 25 suites at 100.0% via `tools/node_runner.py` |
| Pure-Blood unit and integration tests (`blood test`) | **769** tests | Zero failures across VM, JIT, Wasm JIT, TLS, and Node modules |
| Production drop-in smoke suite (`tools/prod_smoke.ts`) | **8 / 8** | `.ts`, `Intl`, `WebAssembly`, `fs`/`zlib`/`crypto`, `worker_threads`, `http`, `WebSocket`, live TLS 1.3 |

## Footprint and benchmarks

On Apple M1 (16 GB RAM, macOS 27.2.1), direct-native `aorta 0.4.0` boots in `5.67 ms` (`5.53 MB` RSS) vs Bun `1.5.0` at `13.03 ms` (`9.14 MB`) and Node `v26.15.1` at `36.27 ms` (`48.91 MB`). `effect@4.2.2` ESM barrel imports finish in `31.3 ms` (`2.4x` faster than Bun, `5.9x` faster than Node), `express@5.3.0` boots in `60.2 ms` (`16.8 MB` RSS), and warm `aorta install --frozen-lockfile` across 550 packages on the Astro 7 + Starlight docs site (`aorta.lock`) finishes in `11.3 ms` at `7.0 MB` RSS. Across the Waves 20-22 core runtime suite, Aorta sweeps all 10 Node suites at `2.14x` geomean over Bun and `5.12x` over Node, uses `5.12x` less peak RAM than Node, and wins `36 / 36` memory benchmarks against both Bun and Node.

## Where to go next

- [Getting started](/docs/getting-started/) to install Aorta via curl, PowerShell, Homebrew, or npm, run JS/TS/Wasm, or build from source.
- [CLI reference](/docs/cli-reference/) for flags, package manager options, module loading, and `NODE_OPTIONS`.
- [Node and Web APIs](/docs/node-and-web-apis/) for the 25 passing Node.js suites and built-in Web APIs.
- [Benchmarks](/docs/benchmarks/) for complete Apple Silicon tables and reproduction commands.
- [Architecture](/docs/architecture/) for the five-layer runtime layout and module map.
