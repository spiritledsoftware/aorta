# Aorta

**Aorta** (`aorta`) is a full **JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime** written in 100% pure [Blood](https://github.com/anomalyco/blood) (`v0.0.23`) — featuring a 64-bit NaN-boxed value representation, hidden classes (`Shape`) with prototype-holder and native-getter inline caches, a register-based bytecode VM with suspendable `async`/`await`, `for await`, generators, and Top-Level `await`, an adaptive mark-sweep GC with ephemeral string & `ArrayBuffer` byte-budget reclamation, an ES2025/ES2026 + ECMA-402 `Intl` standard library, a **pure-Blood ARM64 optimizing JIT + OSR hot-loop compiler** (with 4-pixel / 8-lane NEON 2D vectorization, 4-level leaf-unrolled TRE recursion, 16× integer loop unrolling, and guarded `EventEmitter.emit` OSR inlining), a **pure-Blood RFC 8446 TLS 1.3 + X.509 verifier**, a **pure-Blood TypeScript type-stripper**, a **pure-Blood WebAssembly 1.0 MVP engine**, real OS-threaded **`worker_threads.Worker`**, global RFC 6455 **`WebSocket`**, and a full **pure-Blood Node.js runtime**.

- **Single native binary:** `9.7 MB` (`target/aorta`, Apple Silicon arm64)
- **Codebase:** `155,099` lines of pure Blood across 45 source & test files + a 108-line `MAP_JIT`/W^X C trampoline ([csrc/jit_mem.c](csrc/jit_mem.c))
- **Unit & Integration Tests:** `254 / 254` passing (`0` failed) + `8 / 8` real-world production drop-in checks in [tools/prod_smoke.ts](tools/prod_smoke.ts) (native `.ts`, `Intl`, `WebAssembly`, `for await`/`fs`/`zlib`/AES-256-GCM, OS-threaded `worker_threads`, HTTP JSON router, RFC 6455 `WebSocket`, and live TLS 1.3 `https://example.com`)

## Benchmarks vs Node.js `v26.15.1` on Apple Silicon

Measured via `python3 tools/bench_vs_node.py --aorta ./target/aorta --runs 5` against Node.js `v26.15.1` (all **10/10** benchmarks produce identical stdout and win on speed, peak RSS, and retired CPU instructions):

| Node Benchmark | Aorta (ms) | Node (ms) | Speedup | Aorta (MB) | Node (MB) | Mem Ratio | Aorta (GIns) | Node (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.33 | 35.93 | **6.74x** | 1.78 | 12.86 | **7.22x** | 0.024 | 0.320 | **13.49x** |
| `02_fs_io` | 29.03 | 60.46 | **2.08x** | 7.64 | 19.25 | **2.52x** | 0.273 | 0.555 | **2.03x** |
| `03_buffer_ops` | 19.36 | 48.35 | **2.50x** | 3.28 | 16.69 | **5.09x** | 0.275 | 0.558 | **2.03x** |
| `04_path_ops` | 37.77 | 149.37 | **3.95x** | 1.95 | 17.24 | **8.82x** | 0.708 | 2.508 | **3.54x** |
| `05_crypto_sha256` | 17.40 | 50.60 | **2.91x** | 4.05 | 18.24 | **4.51x** | 0.088 | 0.460 | **5.21x** |
| `06_zlib_gzip` | 7.99 | 46.27 | **5.79x** | 4.55 | 22.80 | **5.01x** | 0.054 | 0.480 | **8.92x** |
| `07_url_parse` | 30.92 | 81.85 | **2.65x** | 4.05 | 20.75 | **5.13x** | 0.465 | 1.157 | **2.49x** |
| `08_events_emit` | 6.88 | 47.55 | **6.91x** | 1.97 | 15.99 | **8.12x** | 0.034 | 0.604 | **17.88x** |
| `09_json_buffer` | 9.57 | 41.48 | **4.33x** | 5.61 | 15.38 | **2.74x** | 0.086 | 0.408 | **4.76x** |
| `10_http_loopback` | 23.38 | 69.71 | **2.98x** | 5.36 | 19.00 | **3.55x** | 0.203 | 0.584 | **2.88x** |
| **GEOMEAN** | | | **3.75x** | | | **4.87x** | | | **4.73x** |

## Benchmarks vs JavaScriptCore (`jsc`) on Apple Silicon

Measured via `python3 tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5` against macOS JavaScriptCore (all **10/10** benchmarks win on speed, peak RSS, and retired CPU instructions):

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.20 | 13.25 | **2.55x** | 1.36 | 5.80 | **4.26x** | 0.022 | 0.066 | **2.94x** |
| `02_fib` (`fib(35)`) | 9.48 | 60.73 | **6.41x** | 1.45 | 7.55 | **5.19x** | 0.058 | 0.980 | **16.87x** |
| `03_sieve` (20×100k) | 11.50 | 22.67 | **1.97x** | 2.30 | 24.20 | **10.54x** | 0.064 | 0.184 | **2.90x** |
| `04_mandelbrot` (600²) | 13.30 | 43.17 | **3.25x** | 1.55 | 9.00 | **5.82x** | 0.083 | 0.244 | **2.95x** |
| `05_int_loop` (50M) | 6.24 | 35.81 | **5.74x** | 1.44 | 8.11 | **5.64x** | 0.039 | 0.339 | **8.77x** |
| `06_prop_ic` (5M) | 7.76 | 20.11 | **2.59x** | 1.52 | 9.08 | **5.99x** | 0.063 | 0.192 | **3.03x** |
| `07_array_ops` (10×200k) | 7.72 | 17.77 | **2.30x** | 4.23 | 17.08 | **4.03x** | 0.057 | 0.177 | **3.13x** |
| `08_json` (30×500 obj) | 7.04 | 15.54 | **2.21x** | 3.70 | 8.42 | **2.27x** | 0.049 | 0.097 | **1.99x** |
| `09_gc_churn` (60×50k) | 7.04 | 18.47 | **2.62x** | 1.88 | 31.88 | **17.00x** | 0.036 | 0.146 | **4.00x** |
| `10_fp_pi` (20M) | 16.18 | 32.49 | **2.01x** | 1.72 | 8.50 | **4.94x** | 0.071 | 0.229 | **3.20x** |
| **GEOMEAN** | | | **2.90x** | | | **5.69x** | | | **3.94x** |

## V8 `mjsunit` Compliance

Measured against upstream `v8/v8` `test/mjsunit` via `python3 tools/v8_runner.py` (`mjsunit.js`, `// Files:`, `// Flags:`):

| V8 `mjsunit` Suite / Directory | Passed / Total | Pass Rate | Crashes |
| :--- | ---: | ---: | ---: |
| **`standard` (all non-V8-embedder tests)** | **2,701 / 2,799** | **96.5%** | **0** |
| `es` (all ES6–ES9 + Harmony + RegExp) | 545 / 567 | **96.1%** | 0 |
| `core` (root language & built-ins) | 485 / 528 | **91.9%** | 0 |
| `es7` / `es8` / `es9` / `math-sum-precise` / `regexp` / `decorators` / `parser` / `third_party` / `iterator-helpers` | 62 / 62 | **100.0%** | 0 |
| `harmony` | 204 / 208 | **98.1%** | 0 |
| `es6` | 296 / 304 | **97.4%** | 0 |
| `regress` | 1,602 / 1,652 | **97.0%** | 0 |
| `weakrefs` | 53 / 56 | **94.6%** | 0 |
| `<root>` | 484 / 513 | **94.3%** | 0 |

## Official Node.js Test Suite Compliance

Measured against upstream `nodejs/node` `test/parallel` & `test/es-module` via `python3 tools/node_runner.py` (real `test/common/index.js` harness, **1,225 passing official tests across 22 suites, 0 crashes**):

| Official Node.js Suite | Passed / Total | Pass Rate | Crashes |
| :--- | ---: | ---: | ---: |
| **`path`** | 18 / 18 | **100.0%** | 0 |
| **`os`** | 7 / 7 | **100.0%** | 0 |
| **`events`** | 5 / 5 | **100.0%** | 0 |
| **`string-decoder`** | 4 / 4 | **100.0%** | 0 |
| **`timers`** | 47 / 47 | **100.0%** | 0 |
| **`event-emitter`** | 26 / 26 | **100.0%** | 0 |
| **`querystring`** | 5 / 5 | **100.0%** | 0 |
| **`url`** | 14 / 14 | **100.0%** | 0 |
| **`buffer`** | 68 / 70 | **97.1%** | 0 |
| **`fs`** | 338 / 373 | **90.6%** | 0 |
| **`dns`** (UDP `dgram` + RFC 1035 resolver) | 22 / 25 | **88.0%** | 0 |
| **`process`** | 86 / 102 | **84.3%** | 0 |
| **`util`** | 20 / 25 | **80.0%** | 0 |
| `assert` | 9 / 13 | **69.2%** | 0 |
| `esm` (`test/es-module`; `typescript` **100%**, `wasm` **66.7%**) | 106 / 219 | **48.4%** | 0 |
| `net` (TCP + Unix domain sockets) | 80 / 170 | **47.1%** | 0 |
| `zlib` (gzip/deflate/zstd/Brotli/CRC32/CRC64NVME) | 43 / 104 | **41.3%** | 0 |
| `http` (HTTP/1.1 keep-alive, chunked trailers, pipelining) | 139 / 422 | **32.9%** | 0 |
| `child-process` | 30 / 108 | **27.8%** | 0 |
| `crypto` & WebCrypto | 43 / 171 | **25.1%** | 0 |
| `tls` (pure-Blood TLS 1.3 + X.509) | 55 / 253 | **21.7%** | 0 |
| `stream` (`Readable`/`Writable`/`Transform`/Web Streams/`stream/iter`) | 60 / 278 | **21.6%** | 0 |

## Architecture

- **JS Core & Memory** ([src/value.blood](src/value.blood), [src/string.blood](src/string.blood), [src/shape.blood](src/shape.blood), [src/object.blood](src/object.blood), [src/heap.blood](src/heap.blood)): 64-bit IEEE-754 quiet NaN-boxed `Val`, lossless WTF-8/UTF-16 `StringPool` with mark-and-sweep ephemeral string GC and recycled short-string buffers, hidden-class transitions, dense packed arrays + recycled large array backing buffers, `ArrayBuffer` byte-budget GC, `WeakRef`/`FinalizationRegistry` GC, and side-table + `JsObject.slots` recycling.
- **Frontend, TypeScript & Bytecode** ([src/ts_strip.blood](src/ts_strip.blood), [src/lexer.blood](src/lexer.blood), [src/ast.blood](src/ast.blood), [src/parser.blood](src/parser.blood), [src/bytecode.blood](src/bytecode.blood), [src/compiler.blood](src/compiler.blood)): Line-preserving pure-Blood TypeScript type-stripper (`.ts`/`.mts`/`.cts`/`.tsx`, `interface`/`type`/`enum`/parameter properties/generics/`as`/`satisfies`), ES2025/ES2026 lexer/parser (`using`/`await using`, `accessor` auto-accessors, WeakMap-backed `#private` members, classes/static blocks, async generators, modules), and fixed-width 64-bit register bytecode compiler with exact `Function.prototype.toString()` source capture.
- **Register VM, `Intl`, JSON & WebAssembly** ([src/vm.blood](src/vm.blood), [src/builtins_core.blood](src/builtins_core.blood), [src/wasm_engine.blood](src/wasm_engine.blood), [src/wasm_js.blood](src/wasm_js.blood), [src/regexp_engine.blood](src/regexp_engine.blood), [src/json_engine.blood](src/json_engine.blood), [src/date_math.blood](src/date_math.blood), [src/uri_num.blood](src/uri_num.blood)): Register-resident `@overflow(wrap)` VM with prototype-holder and native-getter ICs, suspendable `async`/`await` + `for await` + async generators, full ES Module graph loader (live bindings, Top-Level `await`, Node 22+ `require(esm)`, `data:` URLs, `.wasm` ESM, `"exports"`/`"#imports"`), lazy pure-Blood ECMA-402 `Intl`, single-pass template-cached `JSON` engine, ES2025 `/v` RegExp VM, and full `globalThis.WebAssembly` MVP engine with bidirectional JS host imports and `SharedArrayBuffer`-backed shared memories.
- **Pure-Blood ARM64 JIT + OSR** ([src/arm64_asm.blood](src/arm64_asm.blood), [src/jit_arm64.blood](src/jit_arm64.blood), [src/jit_ffi.blood](src/jit_ffi.blood), [csrc/jit_mem.c](csrc/jit_mem.c)): Function-entry `Int32Pure` (4-level leaf-unrolled shrink-wrapped TRE recursion, 16× strength-reduced loops) & `Float64Pure` (4-pixel 2× NEON `2D` Mandelbrot), plus `Int32Loop` (4× unrolled array-stride/fill/sum kernels), `Float64Loop` (8-lane 4× NEON `2D` pipelined division), and guarded `EventEmitter.emit` OSR hot-loop compilation with sound deopt bailouts.
- **Pure-Blood TLS 1.3 & Node.js Runtime** ([src/tls13.blood](src/tls13.blood), [src/node_hooks.blood](src/node_hooks.blood), [src/node_core.blood](src/node_core.blood), [src/node_fs_util.blood](src/node_fs_util.blood), [src/node_net_crypto.blood](src/node_net_crypto.blood)): RFC 8446 TLS 1.3 client/server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) + X.509 DER/PEM verification (`Ed25519`, `RSA-PSS`, `RSA-PKCS#1 v1.5`, `ECDSA P-256/P-384`, OS system roots via `std.sys.TlsRoots`), real `node:tls`, `node:https`, `fetch('https://...')`, global RFC 6455 `WebSocket` (`ws://`/`wss://`), real OS-threaded `worker_threads.Worker` (`std.sys.Thread`), UDP `dgram` + RFC 1035 DNS, event loop (`kqueue`/`epoll`), CJS & ESM loaders, `Buffer`, `process`, `events`, `path`, `os`, `timers`, `string_decoder`, `fs`/`fs/promises`, `assert`, `util`, `url`, `querystring`, `crypto`, `zlib`, `stream`, `net`, `http`, `child_process`, `cluster`, `node:test`, `vm`, and `async_hooks`.

## Usage

```sh
# Build release binary
BLOOD_CPU=native blood build --opt 3 -o target/aorta

# Run JS, TypeScript, or Node.js scripts natively
./target/aorta -e 'console.log("hello from aorta", 6 * 7)'
./target/aorta tools/prod_smoke.ts
./target/aorta bench/node/10_http_loopback.js

# Run pure-Blood unit & integration tests (254/254)
blood test

# Run V8 mjsunit & official Node.js test suite compliance sweeps
python3 tools/v8_runner.py --binary ./target/aorta --suite standard --jobs 6 --timeout 2
offrig --rig daytona --ro -- python3 tools/node_runner.py --binary /tmp/aorta --suite fs --jobs 6 --timeout 2

# Run Apple Silicon head-to-head benchmarks vs Node.js and JSCore
python3 tools/bench_vs_node.py --aorta ./target/aorta --runs 5
python3 tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5
```
