# Aorta

**Aorta** (`aorta`) is a full **JavaScript engine and Node.js-compatible runtime** written in 100% pure [Blood](https://github.com/anomalyco/blood) (`v0.0.23`) — featuring a 64-bit NaN-boxed value representation, hidden classes (`Shape`) with prototype-holder and native-getter inline caches, a register-based bytecode VM with suspendable `async`/`await` and generators, an adaptive mark-sweep GC with ephemeral string & `ArrayBuffer` byte-budget reclamation, an ES2025/ES2026 standard library, a **pure-Blood ARM64 optimizing JIT + OSR hot-loop compiler** (with NEON 2D vectorization, self-recursive upvalue JIT, and guarded `EventEmitter.emit` OSR inlining), and a complete **pure-Blood Node.js runtime** built directly on `std.sys.Host`, `std.crypto`, `std.compress`, `std.enc`, and `std.url`.

- **Single native binary:** `5.6 MB` (`target/aorta`, Apple Silicon arm64)
- **Codebase:** `112,687` lines of pure Blood across 39 source & test files + a 108-line `MAP_JIT`/W^X C trampoline ([csrc/jit_mem.c](csrc/jit_mem.c))
- **Unit tests:** `196/196` passing (Daytona Linux x86_64) + `14/14` native Apple Silicon ARM64 JIT tests passing

## Benchmarks vs Node.js `v26.15.1` on Apple Silicon

Measured via `python3 tools/bench_vs_node.py --aorta target/aorta --runs 3` against Node.js `v26.15.1` (all **10/10** benchmarks produce identical stdout and win on speed, peak RSS, and retired CPU instructions):

| Node Benchmark | Aorta (ms) | Node (ms) | Speedup | Aorta (MB) | Node (MB) | Mem Ratio | Aorta (GIns) | Node (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.76 | 34.78 | **6.04x** | 2.22 | 12.92 | **5.82x** | 0.026 | 0.316 | **12.35x** |
| `02_fs_io` | 28.80 | 59.95 | **2.08x** | 6.92 | 19.21 | **2.77x** | 0.284 | 0.557 | **1.96x** |
| `03_buffer_ops` | 23.66 | 49.98 | **2.11x** | 5.44 | 16.60 | **3.05x** | 0.324 | 0.560 | **1.73x** |
| `04_path_ops` | 97.61 | 148.77 | **1.52x** | 3.05 | 17.27 | **5.67x** | 1.601 | 2.509 | **1.57x** |
| `05_crypto_sha256` | 19.46 | 51.94 | **2.67x** | 4.98 | 18.17 | **3.65x** | 0.109 | 0.463 | **4.25x** |
| `06_zlib_gzip` | 15.42 | 46.85 | **3.04x** | 4.84 | 22.80 | **4.71x** | 0.160 | 0.478 | **2.99x** |
| `07_url_parse` | 64.05 | 96.23 | **1.50x** | 4.06 | 20.88 | **5.14x** | 0.913 | 1.163 | **1.27x** |
| `08_events_emit` | 7.12 | 48.61 | **6.83x** | 2.27 | 15.99 | **7.05x** | 0.035 | 0.608 | **17.31x** |
| `09_json_buffer` | 16.25 | 43.03 | **2.65x** | 4.27 | 15.44 | **3.62x** | 0.196 | 0.407 | **2.08x** |
| `10_http_loopback` | 20.26 | 73.67 | **3.64x** | 5.28 | 18.92 | **3.58x** | 0.138 | 0.593 | **4.29x** |
| **GEOMEAN** | | | **2.83x** | | | **4.32x** | | | **3.32x** |

## Benchmarks vs JavaScriptCore (`jsc`) on Apple Silicon

Measured via `python3 tools/bench_vs_jsc.py --aorta target/aorta --runs 3` against macOS JavaScriptCore (all **10/10** benchmarks win on speed, peak RSS, and retired CPU instructions):

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.64 | 14.45 | **2.56x** | 1.94 | 5.81 | **3.00x** | 0.025 | 0.066 | **2.68x** |
| `02_fib` (`fib(35)`) | 28.26 | 61.11 | **2.16x** | 2.00 | 7.53 | **3.77x** | 0.301 | 0.980 | **3.26x** |
| `03_sieve` (20×100k) | 16.12 | 23.43 | **1.45x** | 2.89 | 24.20 | **8.37x** | 0.148 | 0.187 | **1.26x** |
| `04_mandelbrot` (600²) | 18.36 | 42.90 | **2.34x** | 2.09 | 9.00 | **4.30x** | 0.094 | 0.245 | **2.59x** |
| `05_int_loop` (50M) | 9.53 | 35.93 | **3.77x** | 2.06 | 8.09 | **3.92x** | 0.087 | 0.338 | **3.87x** |
| `06_prop_ic` (5M) | 7.97 | 20.30 | **2.55x** | 2.06 | 9.06 | **4.39x** | 0.065 | 0.192 | **2.95x** |
| `07_array_ops` (10×200k) | 9.12 | 17.75 | **1.95x** | 4.78 | 17.05 | **3.57x** | 0.073 | 0.178 | **2.45x** |
| `08_json` (30×500 obj) | 9.35 | 16.45 | **1.76x** | 3.28 | 8.42 | **2.57x** | 0.089 | 0.097 | **1.10x** |
| `09_gc_churn` (60×50k) | 10.66 | 18.96 | **1.78x** | 2.50 | 31.81 | **12.72x** | 0.060 | 0.147 | **2.44x** |
| `10_fp_pi` (20M) | 15.87 | 38.79 | **2.45x** | 2.27 | 8.52 | **3.76x** | 0.086 | 0.229 | **2.67x** |
| **GEOMEAN** | | | **2.20x** | | | **4.45x** | | | **2.37x** |

## V8 `mjsunit` Compliance

Measured against upstream `v8/v8` `test/mjsunit` via `python3 tools/v8_runner.py` (with `mjsunit.js`, `// Files:`, and `// Flags:` support):

| V8 `mjsunit` Suite / Directory | Passed / Total | Pass Rate | Crashes |
| :--- | ---: | ---: | ---: |
| **`standard` (all non-V8-embedder tests)** | **2,583 / 2,799** | **92.3%** | **0** |
| `es` (all ES6–ES9 + Harmony + RegExp) | 511 / 567 | **90.1%** | 0 |
| `core` (root language & built-ins) | 466 / 528 | **88.3%** | 0 |
| `es7` / `regexp` / `third_party` / `iterator-helpers` | 21 / 21 | **100.0%** | 0 |
| `regress` | 1,544 / 1,652 | **93.5%** | 0 |
| `harmony` | 194 / 208 | **93.3%** | 0 |
| `weakrefs` | 52 / 56 | **92.9%** | 0 |
| `math-sum-precise` | 10 / 11 | **90.9%** | 0 |
| `<root>` | 465 / 513 | **90.6%** | 0 |
| `es6` | 275 / 304 | **90.5%** | 0 |
| `es8` | 9 / 10 | **90.0%** | 0 |

## Official Node.js Test Suite Compliance

Measured against upstream `nodejs/node` `test/parallel` & `test/es-module` via `python3 tools/node_runner.py` (real `test/common/index.js` harness, **858 passing official tests, 0 crashes**):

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
| `buffer` | 55 / 70 | **78.6%** | 0 |
| `util` | 18 / 25 | **72.0%** | 0 |
| `process` | 73 / 102 | **71.6%** | 0 |
| `assert` | 8 / 13 | **61.5%** | 0 |
| `fs` (`--jobs 4` / serial) | 222 / 373 (238 / 373) | **59.5% (63.8%)** | 0 |
| `net` (TCP + Unix domain sockets) | 59 / 170 | **34.7%** | 0 |
| `zlib` (gzip/deflate/zstd/Brotli/CRC32) | 31 / 104 | **29.8%** | 0 |
| `child-process` | 29 / 108 | **26.9%** | 0 |
| `http` (HTTP/1.1 keep-alive & chunked) | 105 / 422 | **24.9%** | 0 |
| `dns` | 6 / 25 | **24.0%** | 0 |
| `crypto` (AES/GCM/ChaCha20/Ed25519/RSA/SHA/HMAC/PBKDF2/scrypt) | 37 / 171 | **21.6%** | 0 |
| `esm` (`test/es-module`) | 42 / 219 | **19.2%** | 0 |
| `stream` (`Readable`/`Writable`/`Transform`/`stream/iter`) | 47 / 278 | **16.9%** | 0 |

## Architecture

- **JS Core & Memory** ([src/value.blood](src/value.blood), [src/string.blood](src/string.blood), [src/shape.blood](src/shape.blood), [src/object.blood](src/object.blood), [src/heap.blood](src/heap.blood)): 64-bit IEEE-754 quiet NaN-boxed `Val`, lossless WTF-8/UTF-16 `StringPool` with mark-and-sweep ephemeral string GC and recycled short-string buffers, hidden-class transitions, dense packed arrays, `ArrayBuffer` byte-budget GC, `WeakRef`/`FinalizationRegistry` GC, and side-table + `JsObject.slots` capacity recycling.
- **Frontend & Bytecode** ([src/lexer.blood](src/lexer.blood), [src/ast.blood](src/ast.blood), [src/parser.blood](src/parser.blood), [src/bytecode.blood](src/bytecode.blood), [src/compiler.blood](src/compiler.blood)): ES2025/ES2026 lexer, arena AST, recursive-descent + Pratt parser (`using`/`await using`, WeakMap-backed `#private` members, classes/static blocks, destructuring, generators, async/await, modules), and fixed-width 64-bit register bytecode compiler with exact `Function.prototype.toString()` source capture.
- **Register VM & Built-ins** ([src/vm.blood](src/vm.blood), [src/builtins_core.blood](src/builtins_core.blood), [src/regexp_engine.blood](src/regexp_engine.blood), [src/json_engine.blood](src/json_engine.blood), [src/date_math.blood](src/date_math.blood), [src/uri_num.blood](src/uri_num.blood)): `@overflow(wrap)` register VM with prototype-holder and native-getter ICs, zero-alloc stack-slice calls, suspendable `async`/`await` & generators, real ES Module graph loader (`import`/`export`/`import.meta`/dynamic `import()`/CJS↔ESM interop), all 13 `Proxy` traps with spec invariants, ES2025 `/v` Unicode Sets RegExp VM, iterative `JSON.parse`, `JSON.rawJSON`, `Iterator.chunks`/`windows`/`zip`, and 10 on-demand lazy built-in groups.
- **Pure-Blood ARM64 JIT + OSR** ([src/arm64_asm.blood](src/arm64_asm.blood), [src/jit_arm64.blood](src/jit_arm64.blood), [src/jit_ffi.blood](src/jit_ffi.blood), [csrc/jit_mem.c](csrc/jit_mem.c)): Function-entry `Int32Pure` (global & CJS self-upvalue shrink-wrapped TRE recursion, 4× unrolled loops) & `Float64Pure` (2-lane NEON `2D` vectorization), plus `Int32Loop`, `Float64Loop`, and guarded `EventEmitter.emit` OSR hot-loop compilation with sound deopt bailouts.
- **Pure-Blood Node.js Runtime** ([src/node_hooks.blood](src/node_hooks.blood), [src/node_core.blood](src/node_core.blood), [src/node_fs_util.blood](src/node_fs_util.blood), [src/node_net_crypto.blood](src/node_net_crypto.blood)): Full event loop (`nextTick`, microtasks, timers, `setImmediate`, `kqueue`/`epoll` via `std.sys.Poll`), CommonJS & ESM loaders, `Buffer`, `process`, `events`, `path` (POSIX/Win32), `os`, `timers`, `string_decoder`, `worker_threads`, `cluster`, `node:test`, `vm`, `async_hooks`, `fs` & `fs/promises`, `assert`, `util`, `url`, `querystring`, `crypto` & WebCrypto, `zlib` (gzip/deflate/zstd/Brotli/CRC32), `stream` & Web Streams, `net` (TCP + Unix domain sockets), `http` (keep-alive + chunked + vectored I/O), `dns`, `child_process`, and global `fetch`/`Headers`/`Request`/`Response`/`URL`/`TextEncoder`/`TextDecoder`.

## Usage

```sh
# Build release binary
BLOOD_CPU=native blood build --opt 3 -o target/aorta

# Run JS / Node.js scripts or inline expressions
./target/aorta -e 'console.log("hello from aorta", 6 * 7)'
./target/aorta -p 'require("node:path").join("/usr", "local", "bin")'
./target/aorta bench/node/10_http_loopback.js

# Run unit tests (offloaded to Daytona via offrig, or local Apple Silicon JIT tests)
offrig --rig daytona --ro -- blood test
BLOOD_JOBS=2 BLOOD_CPU=native blood test src/jit_arm64_tests.blood

# Run V8 mjsunit & official Node.js test suite compliance sweeps
offrig --rig daytona --ro -- python3 tools/v8_runner.py --binary /tmp/aorta --suite standard --jobs 4 --timeout 2
offrig --rig daytona --ro -- python3 tools/node_runner.py --binary /tmp/aorta --suite timers --jobs 4 --timeout 2

# Run Apple Silicon head-to-head benchmarks vs Node.js and JSCore
python3 tools/bench_vs_node.py --aorta target/aorta --runs 3
python3 tools/bench_vs_jsc.py --aorta target/aorta --runs 3
```
