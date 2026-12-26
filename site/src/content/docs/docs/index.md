---
title: Aorta Overview
description: A 16 MB JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime written in pure Blood.
---

**Aorta** (`aorta`) is a JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime written in pure [Blood](https://blood-lang.org) (`v0.0.23`). It compiles to a single 16 MB native binary (`15.99 MB` / `15.25 MiB`) with zero external JavaScript engine, TLS library, or ICU dependency.

## What ships in the binary

- **64-bit NaN-boxed VM and GC:** Register-based bytecode VM (`src/vm.blood`), hidden classes (`Shape`), global, prototype-holder, missing-property, and native-getter inline caches, suspendable `async`/`await`, `for await`, generators, Top-Level `await`, and an adaptive mark-sweep GC with ephemeral string and `ArrayBuffer` byte-budget reclamation.
- **Pure-Blood ARM64 JIT + OSR:** Function-entry and hot-loop compiler (`src/jit_arm64.blood`) covering JS compute, native OSR loops (`path`, `URL`, `Buffer`, `structuredClone`), NEON vectorization, tail-recursion unrolling, and guarded `EventEmitter.emit` inlining.
- **Native TypeScript execution:** Line-preserving pure-Blood type-stripper (`src/ts_strip.blood`) for `.ts`, `.mts`, `.cts`, and `.tsx`.
- **WebAssembly 1.0 MVP + SIMD + ARM64 Wasm JIT:** Pure-Blood engine (`src/wasm_engine.blood`, `src/wasm_js.blood`) with ARM64 JIT compilation, bidirectional JS host imports, `SharedArrayBuffer` shared memories, JS-String Builtins, and direct `.wasm` ESM entrypoints.
- **Pure-Blood TLS 1.3 and Node.js runtime:** RFC 8446 TLS 1.3 client/server and X.509 verifier (`src/tls13.blood`), persistent-poller HTTP/1.1 keep-alive server (`124,669 req/s` at `11.5 MB` RSS), OS-threaded `worker_threads.Worker`, global RFC 6455 `WebSocket`, `fetch`, ECMA-402 `Intl`, and modular `node:*` built-ins.

## Verified test status

| Test corpus | Result | Notes |
| :--- | ---: | :--- |
| Upstream V8 `mjsunit` (`standard`, `es`, `core`) | **3,856 / 3,856** | 3 / 3 suites at 100.0%, zero crashes or timeouts |
| Official Node.js test suites (`test/parallel` and `test/es-module`) | **2,504 / 2,504** | 25 / 25 suites at 100.0% via `tools/node_runner.py` |
| Pure-Blood unit and integration tests (`blood test`) | **283 / 283** | Zero failures across VM, JIT, Wasm JIT, TLS, and Node modules |
| Production drop-in smoke suite (`tools/prod_smoke.ts`) | **8 / 8** | `.ts`, `Intl`, `WebAssembly`, `fs`/`zlib`/`crypto`, `worker_threads`, `http`, `WebSocket`, live TLS 1.3 |

## Footprint and benchmarks

On Apple M1 (macOS, direct binaries), Aorta starts in `4.88 ms` (`1.73 MB` peak RAM), sweeps all 10 Node suites at `2.14x` geomean over Bun 1.5.0 and `5.12x` over Node.js v26.15.1, uses `5.12x` less peak RAM than Node, and wins `36 / 36` memory benchmarks against both Bun and Node across the full showcase suite.

## Where to go next

- [Getting Started](/docs/getting-started/) to install Aorta via curl, PowerShell, Homebrew, or npm, run JS/TS/Wasm, or build from source.
- [CLI Reference](/docs/cli-reference/) for supported flags, module loading, and `NODE_OPTIONS`.
- [Node & Web APIs](/docs/node-and-web-apis/) for the 25 passing Node.js suites and built-in Web APIs.
- [Benchmarks](/docs/benchmarks/) for complete Apple Silicon tables and reproduction scripts.
- [Architecture](/docs/architecture/) for the 5-layer runtime design and module map.
