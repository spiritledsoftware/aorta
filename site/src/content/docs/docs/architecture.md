---
title: Architecture
description: The 5-layer pure-Blood architecture of Aorta, from NaN-boxed values and hidden classes to the ARM64 JIT, WebAssembly JIT, TLS 1.3, and Node.js runtime.
---

Aorta is organized into five tightly coupled layers inside one pure-Blood codebase plus a 108-line C trampoline in `csrc/jit_mem.c`. Sharing one memory model across the JS VM, ARM64 JIT, WebAssembly engine, TLS stack, and Node.js APIs keeps startup RSS at `1.73 MB` and the full release binary at `16 MB` (`15.99 MB` / `15.25 MiB`).

## Layer 1: JS Core and Memory

- `src/value.blood` defines the 64-bit IEEE-754 quiet NaN-boxed `Val`, carrying `f64`, `i32`, booleans, `null`, `undefined`, array holes, and tagged arena IDs for strings, objects, symbols, and BigInts.
- `src/string.blood` implements a lossless WTF-8/UTF-16 `StringPool` with interned atoms, ephemeral string mark-sweep collection, and recycled short-string buffers.
- `src/shape.blood` and `src/object.blood` manage hidden classes (`Shape`), property transition graphs, property attributes, dense packed arrays, and recycled large array backing buffers.
- `src/heap.blood` holds compact arena-indexed `Vec` heaps, adaptive mark-sweep GC, `ArrayBuffer` byte-budget reclamation, ephemeron collection (`WeakMap`, `WeakSet`, `WeakRef`, `FinalizationRegistry`), side-table recycling, and `JsObject.slots` recycling.

## Layer 2: Frontend, TypeScript, and Bytecode

- `src/ts_strip.blood` strips TypeScript annotations (`.ts`, `.mts`, `.cts`, `.tsx`) while preserving line numbers so stack traces stay aligned with original source files. It handles `interface`, `type`, `enum`, generics, constructor parameter properties, `as`, and `satisfies`.
- `src/lexer.blood`, `src/ast.blood`, and `src/parser.blood` implement an ES2025/ES2026 frontend supporting `using`/`await using`, `accessor` auto-accessors, WeakMap-backed `#private` members, class static blocks, async generators, ES Modules, and optional `--allow-natives-syntax`.
- `src/bytecode.blood` and `src/compiler.blood` emit fixed-width 64-bit register bytecode with inline cache slots, fast object-literal `OP_INIT_PROP` initialization, exception handler tables, TDZ checks, closure upvalues, and exact `Function.prototype.toString()` source capture.

## Layer 3: Register VM, `Intl`, JSON, and WebAssembly

- `src/vm.blood` executes register bytecode with `@overflow(wrap)` arithmetic, global and deep prototype-chain inline caches, missing-property and transition caches, dict-epoch invalidation, suspendable `async`/`await`, `for await`, async generators, and a full ES Module graph loader (live bindings, Top-Level `await`, Node 22+ `require(esm)`, `data:` URLs, `.wasm` ESM, `"exports"`, and `"#imports"`).
- `src/builtins_core.blood`, `src/json_engine.blood`, `src/regexp_engine.blood`, `src/date_math.blood`, and `src/uri_num.blood` provide the ES2025/ES2026 standard library, lazy pure-Blood ECMA-402 `Intl`, a single-pass template-cached JSON engine with reusable scratch buffers, and an ES2025 `/v` RegExp VM.
- `src/wasm_engine.blood` and `src/wasm_js.blood` implement `globalThis.WebAssembly` 1.0 MVP + SIMD + JS-String Builtins with a native ARM64 Wasm JIT (supporting `i32`/`i64`/`f64` arithmetic, shifts, rotates, bit counts, structured control flow, self-recursion, and clean trap fallback), bidirectional JS host imports, and `SharedArrayBuffer`-backed shared memories.

## Layer 4: Pure-Blood ARM64 JIT and OSR

- `src/arm64_asm.blood` and `src/jit_arm64.blood` emit ARM64 machine code directly from Blood with zero LLVM JIT runtime dependency.
- Function-entry tiers cover `Int32Pure` (4-level leaf-unrolled shrink-wrapped tail recursion and 16x strength-reduced integer loops) and `Float64Pure` (4-pixel 2x NEON `2D` Mandelbrot kernels).
- On-stack replacement (OSR) hot-loop tiers compile `Int32Loop` (4x unrolled array stride/fill/sum kernels), `Float64Loop` (8-lane 4x NEON `2D` pipelined division), `NativeOsrLoop` (fast paths for `path`, `URL`, `Buffer`, and `structuredClone`), and guarded `EventEmitter.emit` loops with clean deoptimization bailouts back to the bytecode VM.
- `src/jit_ffi.blood` and `csrc/jit_mem.c` (108 lines) form the only C code in the repository: `mmap(..., MAP_JIT)`, Apple Silicon `pthread_jit_write_protect_np` W^X toggling, `sys_icache_invalidate`, and direct C-ABI trampolines into emitted machine code.

## Layer 5: Pure-Blood TLS 1.3 and Modular Node.js Runtime

- `src/tls13.blood` implements RFC 8446 TLS 1.3 client/server handshakes (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) and X.509 DER/PEM verification (`Ed25519`, `RSA-PSS`, `RSA-PKCS#1 v1.5`, `ECDSA P-256/P-384`, OS system roots via `std.sys.TlsRoots`).
- `src/node_hooks.blood`, `src/node_core.blood`, `src/node_fs_util.blood`, `src/node_net_crypto.blood`, `src/node_net_http.blood`, `src/node_stream.blood`, `src/node_crypto.blood`, `src/node_tls_ws.blood`, `src/node_zlib.blood`, and `src/node_child_process.blood` implement the persistent-poller event loop (`kqueue`/`epoll`), zero-copy `Buffer` encoding and SIMD scans, keep-alive HTTP/1.1 header caching, CJS and ESM loaders, OS-threaded `worker_threads.Worker`, RFC 6455 `WebSocket`, UDP `dgram` + RFC 1035 DNS, HTTP/2, crypto, zlib, streams, and child processes.
