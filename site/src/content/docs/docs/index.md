---
title: Aorta Overview
description: A 14 MB JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime written in pure Blood.
---

**Aorta** (`aorta`) is a JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime written in pure [Blood](https://blood-lang.org) (`v0.0.23`). It compiles to a single 14 MB native binary with zero external JavaScript engine, TLS library, or ICU dependency.

## What ships in the binary

- **64-bit NaN-boxed VM and GC:** Register-based bytecode VM (`src/vm.blood`), hidden classes (`Shape`), prototype-holder and native-getter inline caches, suspendable `async`/`await`, `for await`, generators, Top-Level `await`, and an adaptive mark-sweep GC with ephemeral string and `ArrayBuffer` byte-budget reclamation.
- **Pure-Blood ARM64 JIT + OSR:** Function-entry and hot-loop compiler (`src/jit_arm64.blood`) with 4-pixel and 8-lane NEON vectorization, 4-level leaf-unrolled tail recursion, 16x integer loop unrolling, and guarded `EventEmitter.emit` inlining.
- **Native TypeScript execution:** Line-preserving pure-Blood type-stripper (`src/ts_strip.blood`) for `.ts`, `.mts`, `.cts`, and `.tsx`.
- **WebAssembly 1.0 MVP + SIMD:** Pure-Blood engine (`src/wasm_engine.blood`) with JS host imports, `SharedArrayBuffer` shared memories, JS-String Builtins, and direct `.wasm` ESM entrypoints.
- **Pure-Blood TLS 1.3 and Node.js runtime:** RFC 8446 TLS 1.3 client/server and X.509 verifier (`src/tls13.blood`), OS-threaded `worker_threads.Worker`, global RFC 6455 `WebSocket`, `fetch`, ECMA-402 `Intl`, and modular `node:*` built-ins.

## Verified test status

| Test corpus | Result | Notes |
| :--- | ---: | :--- |
| Upstream V8 `mjsunit` (`standard`, `es`, `core`) | **3,856 / 3,856** | 3 / 3 suites at 100.0%, zero crashes or timeouts |
| Official Node.js test suites (`test/parallel` and `test/es-module`) | **2,504 / 2,504** | 25 / 25 suites at 100.0% via `tools/node_runner.py` |
| Pure-Blood unit and integration tests (`blood test`) | **272 / 272** | Zero failures across VM, JIT, TLS, Wasm, and Node modules |
| Production drop-in smoke suite (`tools/prod_smoke.ts`) | **8 / 8** | `.ts`, `Intl`, `WebAssembly`, `fs`/`zlib`/`crypto`, `worker_threads`, `http`, `WebSocket`, live TLS 1.3 |

## Codebase size

Aorta is `216,239` lines of pure Blood plus a 108-line `MAP_JIT` and W^X C trampoline in `csrc/jit_mem.c`.

## Where to go next

- [Getting Started](/docs/getting-started/) to install Aorta via curl, PowerShell, Homebrew, or npm, run JS/TS/Wasm, or build from source.
- [CLI Reference](/docs/cli-reference/) for supported flags, module loading, and `NODE_OPTIONS`.
- [Node & Web APIs](/docs/node-and-web-apis/) for the 25 passing Node.js suites and built-in Web APIs.
- [Benchmarks](/docs/benchmarks/) for complete Apple Silicon tables and reproduction scripts.
- [Architecture](/docs/architecture/) for the 5-layer runtime design and module map.
