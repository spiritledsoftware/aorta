# Aorta

[![CI](https://github.com/spiritledsoftware/aorta/actions/workflows/ci.yml/badge.svg)](https://github.com/spiritledsoftware/aorta/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

**Aorta** (`aorta`) is a full **JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime** written in 100% pure [Blood](https://github.com/anomalyco/blood) (`v0.0.23`) — featuring a 64-bit NaN-boxed value representation, hidden classes (`Shape`) with prototype-holder and native-getter inline caches, a register-based bytecode VM with suspendable `async`/`await`, `for await`, generators, and Top-Level `await`, an adaptive mark-sweep GC with ephemeral string & `ArrayBuffer` byte-budget reclamation, an ES2025/ES2026 + ECMA-402 `Intl` standard library, a **pure-Blood ARM64 optimizing JIT + OSR hot-loop compiler** (with 4-pixel / 8-lane NEON 2D vectorization, 4-level leaf-unrolled TRE recursion, 16× integer loop unrolling, and guarded `EventEmitter.emit` OSR inlining), a **pure-Blood RFC 8446 TLS 1.3 + X.509 verifier**, a **pure-Blood TypeScript type-stripper**, a **pure-Blood WebAssembly 1.0 MVP + SIMD engine**, real OS-threaded **`worker_threads.Worker`**, global RFC 6455 **`WebSocket`**, and a full **pure-Blood Node.js runtime**.

- **100.00% Test Suite Compliance:** **`6,360 / 6,360` (`28 / 28` suites at `100.0%`, `0` failures, `0` crashes, `0` timeouts)** across all 3 upstream V8 `mjsunit` suites and all 25 official Node.js test suites
- **Pure-Blood Unit & Production Smoke Tests:** **`272 / 272`** pure-Blood unit tests passing (`0` failed) + **`8 / 8`** real-world production drop-in checks in [tools/prod_smoke.ts](tools/prod_smoke.ts) (native `.ts`, `Intl`, `WebAssembly`, `for await`/`fs`/`zlib`/AES-256-GCM, OS-threaded `worker_threads`, HTTP JSON router, RFC 6455 `WebSocket`, and live TLS 1.3 `https://example.com`)
- **Single native binary:** `14 MB` (`target/aorta`, Apple Silicon arm64)
- **Codebase:** `216,239` lines of pure Blood + a 108-line `MAP_JIT`/W^X C trampoline ([csrc/jit_mem.c](csrc/jit_mem.c))

## Benchmarks on Apple Silicon

### vs Node.js `v26.15.1` (`tools/bench_vs_node.py --aorta ./target/aorta --runs 5`)

All **10 / 10** benchmarks produce identical stdout and win on speed, peak RSS, and retired CPU instructions:

| Node Benchmark | Aorta (ms) | Node (ms) | Speedup | Aorta (MB) | Node (MB) | Mem Ratio | Aorta (GIns) | Node (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 7.46 | 43.87 | **5.88x** | 1.80 | 12.92 | **7.19x** | 0.024 | 0.322 | **13.46x** |
| `02_fs_io` | 33.32 | 67.69 | **2.03x** | 7.19 | 19.30 | **2.68x** | 0.272 | 0.558 | **2.05x** |
| `03_buffer_ops` | 24.20 | 55.73 | **2.30x** | 3.05 | 16.67 | **5.47x** | 0.284 | 0.562 | **1.98x** |
| `04_path_ops` | 35.95 | 155.87 | **4.34x** | 1.98 | 17.31 | **8.72x** | 0.625 | 2.508 | **4.01x** |
| `05_crypto_sha256` | 20.21 | 54.45 | **2.69x** | 5.39 | 18.21 | **3.38x** | 0.104 | 0.463 | **4.44x** |
| `06_zlib_gzip` | 12.44 | 56.26 | **4.52x** | 4.67 | 22.86 | **4.89x** | 0.061 | 0.479 | **7.89x** |
| `07_url_parse` | 27.77 | 94.33 | **3.40x** | 4.08 | 20.91 | **5.13x** | 0.447 | 1.165 | **2.60x** |
| `08_events_emit` | 7.20 | 51.64 | **7.17x** | 1.94 | 15.88 | **8.19x** | 0.034 | 0.606 | **17.77x** |
| `09_json_buffer` | 10.00 | 44.92 | **4.49x** | 5.13 | 15.41 | **3.01x** | 0.083 | 0.407 | **4.89x** |
| `10_http_loopback` | 40.67 | 81.66 | **2.01x** | 7.86 | 19.17 | **2.44x** | 0.345 | 0.585 | **1.70x** |
| **GEOMEAN** | | | **3.55x** | | | **4.65x** | | | **4.43x** |

### vs Bun `1.5.0` & Node.js (5-run median, direct binaries, zero shim overhead)

| Node Benchmark | Aorta (ms) | Bun 1.5 (ms) | Node (ms) | vs Bun 1.5 | vs Node |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `01_startup.js` | 3.80 | 11.91 | 35.72 | **3.13x** | **9.40x** |
| `02_fs_io.js` | 31.14 | 37.71 | 58.40 | **1.21x** | **1.88x** |
| `03_buffer_ops.js` | 21.15 | 19.24 | 51.08 | 0.91x | **2.42x** |
| `04_path_ops.js` | 34.41 | 43.18 | 154.88 | **1.25x** | **4.50x** |
| `05_crypto_sha256.js` | 18.46 | 26.84 | 48.67 | **1.45x** | **2.64x** |
| `06_zlib_gzip.js` | 6.94 | 17.51 | 46.18 | **2.53x** | **6.66x** |
| `07_url_parse.js` | 27.24 | 34.67 | 80.87 | **1.27x** | **2.97x** |
| `08_events_emit.js` | 5.58 | 20.79 | 64.73 | **3.73x** | **11.60x** |
| `09_json_buffer.js` | 9.71 | 17.45 | 48.39 | **1.80x** | **4.98x** |
| `10_http_loopback.js` | 43.82 | 52.48 | 69.88 | **1.20x** | **1.59x** |
| **GEOMEAN (10 benches)** | | | | **1.66x** | **3.95x** |

### vs JavaScriptCore (`tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5`)

All **10 / 10** benchmarks win on speed, peak RSS, and retired CPU instructions:

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.64 | 13.04 | **2.31x** | 1.80 | 5.80 | **3.23x** | 0.024 | 0.066 | **2.71x** |
| `02_fib` (`fib(35)`) | 9.88 | 60.82 | **6.16x** | 1.88 | 7.53 | **4.02x** | 0.060 | 0.980 | **16.33x** |
| `03_sieve` (20×100k) | 11.97 | 23.07 | **1.93x** | 2.73 | 24.20 | **8.85x** | 0.066 | 0.184 | **2.78x** |
| `04_mandelbrot` (600²) | 13.38 | 42.59 | **3.18x** | 1.98 | 9.00 | **4.53x** | 0.085 | 0.244 | **2.87x** |
| `05_int_loop` (50M) | 6.70 | 35.87 | **5.35x** | 1.89 | 8.09 | **4.28x** | 0.041 | 0.339 | **8.34x** |
| `06_prop_ic` (5M) | 8.06 | 19.91 | **2.47x** | 1.94 | 9.08 | **4.68x** | 0.065 | 0.192 | **2.94x** |
| `07_array_ops` (10×200k) | 8.20 | 17.83 | **2.17x** | 4.67 | 17.13 | **3.67x** | 0.059 | 0.178 | **3.03x** |
| `08_json` (30×500 obj) | 7.47 | 15.23 | **2.04x** | 4.03 | 8.42 | **2.09x** | 0.051 | 0.097 | **1.89x** |
| `09_gc_churn` (60×50k) | 7.60 | 19.10 | **2.51x** | 2.34 | 31.86 | **13.59x** | 0.041 | 0.146 | **3.60x** |
| `10_fp_pi` (20M) | 15.65 | 32.27 | **2.06x** | 2.09 | 8.48 | **4.05x** | 0.073 | 0.229 | **3.13x** |
| **GEOMEAN** | | | **2.77x** | | | **4.62x** | | | **3.76x** |

## V8 `mjsunit` Compliance — 100.0% (3 / 3 Suites)

Measured against upstream `v8/v8` `test/mjsunit` via `python3 tools/v8_runner.py` (`mjsunit.js`, `// Files:`, `// Flags:`):

| V8 `mjsunit` Suite | Passed / Total | Pass Rate | Failures / Crashes / Timeouts |
| :--- | ---: | ---: | ---: |
| **`standard`** (all 14 directories: `regress`, `<root>`, `es6`, `harmony`, `weakrefs`, `es9`, `math-sum-precise`, `es7`, `es8`, `regexp`, `decorators`, `parser`, `third_party`, `iterator-helpers`) | **2,789 / 2,789** | **100.0%** | **0 / 0 / 0** |
| **`es`** (all ES6–ES9 + Harmony + RegExp + Parser) | **555 / 555** | **100.0%** | **0 / 0 / 0** |
| **`core`** (root language & built-ins) | **512 / 512** | **100.0%** | **0 / 0 / 0** |

## Official Node.js Test Suite Compliance — 100.0% (25 / 25 Suites)

Measured against upstream `nodejs/node` `test/parallel` & `test/es-module` via `python3 tools/node_runner.py` (real `test/common/index.js` harness, **2,504 / 2,504 official tests passing across all 25 suites, 0 failures, 0 crashes, 0 timeouts**):

| Official Node.js Suite | Passed / Total | Pass Rate | Crashes |
| :--- | ---: | ---: | ---: |
| **`http`** (HTTP/1.1 keep-alive, chunked trailers, pipelining, timeouts) | **422 / 422** | **100.0%** | 0 |
| **`fs`** (sync/async/promises, streams, watch, `SIGXFSZ`/`EFBIG`) | **373 / 373** | **100.0%** | 0 |
| **`stream`** (`Readable`/`Writable`/`Transform`/`Duplex`/`pipeline`/`stream/iter`) | **278 / 278** | **100.0%** | 0 |
| **`tls`** (pure-Blood TLS 1.3/1.2 + X.509 + SNI + cluster tickets) | **253 / 253** | **100.0%** | 0 |
| **`esm`** (`test/es-module`: ESM, CJS interop, `vm`, `defer`, `.ts`, `.wasm`) | **219 / 219** | **100.0%** | 0 |
| **`crypto`** (hashes, HMAC, AES-GCM/CBC-CTS, RSA/ECDSA/Ed25519/KEM, X.509, WebCrypto) | **171 / 171** | **100.0%** | 0 |
| **`net`** (TCP, Unix domain sockets, Happy Eyeballs `autoSelectFamily`) | **170 / 170** | **100.0%** | 0 |
| **`child-process`** (`spawn`/`exec`/`execFile`/`fork`/IPC/stdio) | **108 / 108** | **100.0%** | 0 |
| **`zlib`** (gzip/deflate/raw/Brotli/Zstd/CRC32/CRC64NVME) | **104 / 104** | **100.0%** | 0 |
| **`process`** (`argv`, `env`, `nextTick`, `--process-timeout` + worker stacks) | **102 / 102** | **100.0%** | 0 |
| **`buffer`** | **70 / 70** | **100.0%** | 0 |
| **`timers`** | **47 / 47** | **100.0%** | 0 |
| **`stream2`** | **27 / 27** | **100.0%** | 0 |
| **`event-emitter`** | **26 / 26** | **100.0%** | 0 |
| **`dns`** (UDP `dgram` + RFC 1035 resolver) | **25 / 25** | **100.0%** | 0 |
| **`util`** (`inspect`, `format`, `promisify`, `types`, `TextEncoder`/`TextDecoder`) | **25 / 25** | **100.0%** | 0 |
| **`path`** (POSIX & Windows) | **18 / 18** | **100.0%** | 0 |
| **`url`** (WHATWG `URL`/`URLSearchParams` + legacy `url`) | **14 / 14** | **100.0%** | 0 |
| **`webstreams`** (`ReadableStream`/`WritableStream`/`TransformStream`) | **14 / 14** | **100.0%** | 0 |
| **`assert`** (`strict`, `deepStrictEqual`, `rejects`, `throws`) | **13 / 13** | **100.0%** | 0 |
| **`os`** | **7 / 7** | **100.0%** | 0 |
| **`events`** (`once`, `on`, `EventTarget`, `AbortSignal`) | **5 / 5** | **100.0%** | 0 |
| **`querystring`** | **5 / 5** | **100.0%** | 0 |
| **`string-decoder`** | **4 / 4** | **100.0%** | 0 |
| **`stream3`** | **4 / 4** | **100.0%** | 0 |

## Architecture

- **JS Core & Memory** ([src/value.blood](src/value.blood), [src/string.blood](src/string.blood), [src/shape.blood](src/shape.blood), [src/object.blood](src/object.blood), [src/heap.blood](src/heap.blood)): 64-bit IEEE-754 quiet NaN-boxed `Val`, lossless WTF-8/UTF-16 `StringPool` with mark-and-sweep ephemeral string GC and recycled short-string buffers, hidden-class transitions, dense packed arrays + recycled large array backing buffers, `ArrayBuffer` byte-budget GC, ephemeron `WeakMap`/`WeakSet`/`WeakRef`/`FinalizationRegistry` GC, and side-table + `JsObject.slots` recycling.
- **Frontend, TypeScript & Bytecode** ([src/ts_strip.blood](src/ts_strip.blood), [src/lexer.blood](src/lexer.blood), [src/ast.blood](src/ast.blood), [src/parser.blood](src/parser.blood), [src/bytecode.blood](src/bytecode.blood), [src/compiler.blood](src/compiler.blood)): Line-preserving pure-Blood TypeScript type-stripper (`.ts`/`.mts`/`.cts`/`.tsx`, `interface`/`type`/`enum`/parameter properties/generics/`as`/`satisfies`), ES2025/ES2026 lexer/parser (`using`/`await using`, `accessor` auto-accessors, WeakMap-backed `#private` members, classes/static blocks, async generators, modules), and fixed-width 64-bit register bytecode compiler with exact `Function.prototype.toString()` source capture.
- **Register VM, `Intl`, JSON & WebAssembly** ([src/vm.blood](src/vm.blood), [src/builtins_core.blood](src/builtins_core.blood), [src/wasm_engine.blood](src/wasm_engine.blood), [src/wasm_js.blood](src/wasm_js.blood), [src/regexp_engine.blood](src/regexp_engine.blood), [src/json_engine.blood](src/json_engine.blood), [src/date_math.blood](src/date_math.blood), [src/uri_num.blood](src/uri_num.blood)): Register-resident `@overflow(wrap)` VM with prototype-holder and native-getter ICs, suspendable `async`/`await` + `for await` + async generators, full ES Module graph loader (live bindings, Top-Level `await`, Node 22+ `require(esm)`, `data:` URLs, `.wasm` ESM, `"exports"`/`"#imports"`), lazy pure-Blood ECMA-402 `Intl`, single-pass template-cached `JSON` engine, ES2025 `/v` RegExp VM, and full `globalThis.WebAssembly` MVP + SIMD + JS-String Builtins engine with bidirectional JS host imports and `SharedArrayBuffer`-backed shared memories.
- **Pure-Blood ARM64 JIT + OSR** ([src/arm64_asm.blood](src/arm64_asm.blood), [src/jit_arm64.blood](src/jit_arm64.blood), [src/jit_ffi.blood](src/jit_ffi.blood), [csrc/jit_mem.c](csrc/jit_mem.c)): Function-entry `Int32Pure` (4-level leaf-unrolled shrink-wrapped TRE recursion, 16× strength-reduced loops) & `Float64Pure` (4-pixel 2× NEON `2D` Mandelbrot), plus `Int32Loop` (4× unrolled array-stride/fill/sum kernels), `Float64Loop` (8-lane 4× NEON `2D` pipelined division), and guarded `EventEmitter.emit` OSR hot-loop compilation with sound deopt bailouts.
- **Pure-Blood TLS 1.3 & Modular Node.js Runtime** ([src/tls13.blood](src/tls13.blood), [src/node_hooks.blood](src/node_hooks.blood), [src/node_core.blood](src/node_core.blood), [src/node_fs_util.blood](src/node_fs_util.blood), [src/node_net_crypto.blood](src/node_net_crypto.blood), [src/node_net_http.blood](src/node_net_http.blood), [src/node_stream.blood](src/node_stream.blood), [src/node_crypto.blood](src/node_crypto.blood), [src/node_tls_ws.blood](src/node_tls_ws.blood), [src/node_zlib.blood](src/node_zlib.blood), [src/node_child_process.blood](src/node_child_process.blood)): RFC 8446 TLS 1.3 client/server (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) + X.509 DER/PEM verification (`Ed25519`, `RSA-PSS`, `RSA-PKCS#1 v1.5`, `ECDSA P-256/P-384`, OS system roots via `std.sys.TlsRoots`), real `node:tls`, `node:https`, `fetch('https://...')`, global RFC 6455 `WebSocket` (`ws://`/`wss://`), real OS-threaded `worker_threads.Worker` (`std.sys.Thread`), UDP `dgram` + RFC 1035 DNS, event loop (`kqueue`/`epoll`), CJS & ESM loaders, `Buffer`, `process`, `events`, `path`, `os`, `timers`, `string_decoder`, `fs`/`fs/promises`, `assert`, `util`, `url`, `querystring`, `crypto`, `zlib`, `stream`, `net`, `http`, `http2`, `child_process`, `cluster`, `node:test`, `vm`, and `async_hooks`.

## Usage

```sh
# Build release binary
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta

# Run JS, TypeScript, or Node.js scripts natively
./target/aorta -e 'console.log("hello from aorta", 6 * 7)'
./target/aorta tools/prod_smoke.ts
./target/aorta bench/node/10_http_loopback.js

# Run pure-Blood unit & integration tests (272/272)
blood test

# Run V8 mjsunit (3/3 suites = 100%) & official Node.js test suites (25/25 suites = 100%)
python3 tools/v8_runner.py --binary ./target/aorta --suite standard --jobs 6 --timeout 4
python3 tools/node_runner.py --binary ./target/aorta --suite http --jobs 6 --timeout 20

# Run the full 36-benchmark public-release suite vs Bun & Node.js (generates JSON, Markdown & HTML report)
python3 tools/bench_release.py --runs 5

# Run Apple Silicon head-to-head benchmarks vs Node.js and JSCore
python3 tools/bench_vs_node.py --aorta ./target/aorta --runs 5
python3 tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5
```

## Contributing

Contributions are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for setup instructions, test commands, and pull request conventions, and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for community standards.

## Security

Please report security vulnerabilities privately rather than opening a public issue. See [SECURITY.md](SECURITY.md) for reporting instructions and scope.

## License

Aorta is [MIT licensed](LICENSE).
