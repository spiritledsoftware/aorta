---
title: Architecture
description: Five-layer pure-Blood architecture of Aorta covering the NaN-boxed heap, bytecode VM, ARM64 and x86_64 JITs, WebAssembly JIT, TLS 1.3, and Node.js runtime.
---

Aorta is built in five layers inside one pure-Blood codebase plus a 28-line C shim in `csrc/jit_mem.c` and an 11-line `csrc/proc_exit.c`. Sharing one memory model across the JS VM, ARM64 and x86_64 JITs, WebAssembly engine, TLS stack, package manager, and Node.js APIs keeps minimal startup RSS at `1.73 MB` and the full release binary at `16 MB` (`15.99 MB` / `15.25 MiB`).

## Layer 1: JS core and memory

- `src/value.blood` defines the 64-bit IEEE-754 quiet NaN-boxed `Val`, carrying `f64`, `i32`, booleans, `null`, `undefined`, array holes, and tagged arena IDs for strings, objects, symbols, and BigInts.
- `src/string.blood` implements a lossless WTF-8/UTF-16 `StringPool` with interned atoms, ephemeral string mark-sweep collection, recycled string IDs, and recycled large byte buffers.
- `src/shape.blood` and `src/object.blood` manage hidden classes (`Shape`), property transition graphs, property attributes, dense packed arrays, and recycled large array backing buffers.
- `src/heap.blood` holds the fixed-base `ObjCellCage` object heap and arena side tables, adaptive mark-sweep GC, `ArrayBuffer` byte-budget reclamation, ephemeron collection (`WeakMap`, `WeakSet`, `WeakRef`, `FinalizationRegistry`), and side-table recycling.

## Layer 2: Frontend, TypeScript, and bytecode

- `src/ts_strip.blood` strips TypeScript annotations (`.ts`, `.mts`, `.cts`, `.tsx`) while preserving line numbers so stack traces stay aligned with source files. It handles `interface`, `type`, `enum`, generics, constructor parameter properties, `as`, and `satisfies`.
- `src/lexer.blood`, `src/ast.blood`, and `src/parser.blood` implement an ES2025/ES2026 frontend supporting `using`/`await using`, `accessor` auto-accessors, WeakMap-backed `#private` members, class static blocks, async generators, ES Modules, and optional `--allow-natives-syntax`.
- `src/bytecode.blood` and `src/compiler.blood` emit fixed-width 64-bit register bytecode with inline cache slots, fast object-literal `OP_INIT_PROP` initialization, exception handler tables, TDZ checks, closure upvalues, and exact `Function.prototype.toString()` source capture.

## Layer 3: Register VM, `Intl`, JSON, and WebAssembly

- `src/vm.blood` executes register bytecode with `@overflow(wrap)` arithmetic, global and deep prototype-chain inline caches, missing-property and transition caches, dict-epoch invalidation, suspendable `async`/`await`, `for await`, async generators, and a full ES Module graph loader (live bindings, Top-Level `await`, Node 22+ `require(esm)`, `data:` URLs, `.wasm` ESM, `"exports"`, and `"#imports"`).
- `src/builtins_core.blood`, `src/json_engine.blood`, `src/regexp_engine.blood`, `src/date_math.blood`, and `src/uri_num.blood` provide the ES2025/ES2026 standard library, lazy pure-Blood ECMA-402 `Intl`, a single-pass template-cached JSON engine with reusable scratch buffers, and an ES2025 `/v` RegExp VM.
- `src/wasm_engine.blood` and `src/wasm_js.blood` implement `globalThis.WebAssembly` 1.0 MVP (plus bulk-memory, sign-extension, saturating-truncation extensions, and `v128.const`) and JS-String Builtins with a native ARM64 Wasm JIT (supporting `i32`/`i64`/`f64` arithmetic, shifts, rotates, bit counts, structured control flow, self-recursion, and clean trap fallback), bidirectional JS host imports, and `SharedArrayBuffer`-backed shared memories.

## Layer 4: Pure-Blood ARM64 and x86_64 JIT and OSR

- `src/jit_ir.blood` holds the architecture-neutral baseline analysis shared across backends (`BaselineAnalysis` liveness/pinning/fusion data, `DataIcFeedback`, closure-capture masks, and the `for-of` loop matcher); the Tier-2 IR, guard metadata, and deopt descriptors live in `src/jit_opt.blood`.
- `src/arm64_asm.blood` and `src/jit_baseline_arm64.blood`/`src/jit_opt_arm64.blood` emit ARM64 machine code directly from Blood with no LLVM JIT dependency. `src/x86_64_asm.blood` and `src/jit_baseline_x86_64.blood`/`src/jit_opt_x86_64.blood` emit native x86_64 machine code for System V AMD64 and Windows x64 ABIs with SSE2 kernels.
- Function-entry tiers are the Baseline native-CallFrame JIT (`src/jit_baseline_arm64.blood`, `src/jit_baseline_x86_64.blood`) and the Tier-2 optimizing JIT (`src/jit_opt.blood` with `src/jit_opt_arm64.blood` / `src/jit_opt_x86_64.blood`), covering SSA/range analysis, GVN/CSE, LICM, polymorphic inlining, a live-range register allocator, and a pure-i32 self-recursion fast entry.
- On-stack replacement (OSR): Baseline compiles eligible loops (`jit_baseline_osr_loop_eligible`), and Tier-2 synthesizes up to 4 loop-header OSR entry stubs plus loop-region OSR slices, with Multi-Frame OSR Exit deoptimization back to Baseline/bytecode.
- `src/jit_ffi.blood`, `src/jit_os.blood`, and `src/jit_rt_blood.blood` implement the JIT OS/FFI layer in pure Blood: `mmap(..., MAP_JIT)`/`VirtualAlloc` RX allocation, Apple Silicon `pthread_jit_write_protect_np` W^X toggling, `sys_icache_invalidate`, and RX tail-jump thunks. The repository's only C code is `csrc/jit_mem.c` (28 lines: `aorta_jit_raw_slice_ptr`, `aorta_jit_clear_cache`, `aorta_jit_cur_sp`) and `csrc/proc_exit.c` (11 lines: `aorta_proc_exit`).

## Layer 5: Pure-Blood TLS 1.3, Node.js runtime, and package manager

- `src/tls13.blood` implements RFC 8446 TLS 1.3 client and server handshakes (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) and X.509 DER/PEM verification (`Ed25519`, `RSA-PSS`, `RSA-PKCS#1 v1.5`, `ECDSA P-256/P-384`, OS system roots via `std.sys.TlsRoots`).
- `src/node_hooks.blood`, `src/node_core.blood`, `src/node_fs_util.blood`, `src/node_net_crypto.blood`, `src/node_net_http.blood`, `src/node_stream.blood`, `src/node_crypto.blood`, `src/node_tls_ws.blood`, `src/node_zlib.blood`, and `src/node_child_process.blood` implement the persistent-poller event loop (`kqueue`/`epoll`), zero-copy `Buffer` encoding and SIMD scans, keep-alive HTTP/1.1 header caching, CJS and ESM loaders, OS-threaded `worker_threads.Worker`, RFC 6455 `WebSocket`, UDP `dgram` and RFC 1035 DNS, HTTP/2, crypto, zlib, streams, and child processes.
- The built-in package manager reads `pnpm-lock.yaml`, `bun.lock`, `package-lock.json`, and plain-text `aorta.lock` files, links packages from a global virtual store, migrates lockfiles via `aorta migrate`, and intercepts child `node` invocations when `--aorta` is active.
