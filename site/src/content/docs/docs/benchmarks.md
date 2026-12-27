---
title: Benchmarks
description: Direct-native v0.4.0 real-world project benchmarks, 16 micro-probes, and the 36-benchmark Apple Silicon core runtime ledger comparing Aorta against Bun 1.5.0, Node.js v26.15.1, and JavaScriptCore.
---

Every benchmark runs the exact same script across runtimes and checks stdout parity before recording timings. The top sections report the direct-native `v0.4.0` real-world project and micro-probe audit (Apple M1, 16 GB RAM, macOS 27.2.1), followed by the Waves 20-22 (`a6540ec`) 36-benchmark core runtime, memory, and HTTP server ledger.

## Direct-native v0.4.0 real-world & micro-probe audit

### Environment and methodology

| Field | Value |
| :--- | :--- |
| **Machine** | Apple M1 · 8 cores · 16.0 GB RAM · `arm64` |
| **OS** | macOS 27.2.1 (Build 26B131) |
| **Aorta binary** | Direct native Mach-O `@spiritledsoftware/aorta-darwin-arm64@0.4.0` (`bin/aorta`, `aorta 0.4.0`) |
| **Bun** | `1.5.0` (direct binary) |
| **Node.js** | `v26.15.1` (direct binary) |
| **Protocol** | Sequential execution, zero concurrent builds, median of 3 runs via `/usr/bin/time -l` (median of 5 for cold startup) |

Invoking Aorta through `npm` or `mise` (`node_modules/.bin/aorta`) adds roughly `50 ms` and `52.8 MB` of Node.js JS-wrapper overhead on every process launch. Installing the native binary directly (`brew install`, `install.sh`, or the platform package `bin/aorta`) avoids that wrapper completely.

### Cold startup and built-in package manager

| Workload | Aorta 0.4.0 (native) | Bun 1.5.0 | Node v26.15.1 | vs Bun | vs Node |
| :--- | ---: | ---: | ---: | :--- | :--- |
| Cold startup (`-e '1+1'`, med of 5) | **5.67 ms / 5.53 MB** | 13.03 ms / 9.14 MB | 36.27 ms / 48.91 MB | **2.3x faster**, **1.7x less RSS** | **6.4x faster**, **8.8x less RSS** |
| `site/` `aorta install --frozen-lockfile` (warm, `aorta.lock`, med of 3) | **11.3 ms / 7.0 MB** | n/a | n/a | Native PM (`aorta.lock`) | Native PM (`aorta.lock`) |

### 14 real-world JS/TS project probes (`rw01` to `rw14`, direct-native `0.4.0`, median of 3)

| Probe | Aorta 0.4.0 (ms / MB) | Aorta `--no-jit` (ms / MB) | Bun 1.5.0 (ms / MB) | Node v26.15.1 (ms / MB) | Notes and parity |
| :--- | ---: | ---: | ---: | ---: | :--- |
| `rw11_repo_skills_check_refs` (real TS CLI) | **12.7 ms / 12.8 MB** | 12.4 ms / 12.9 MB | 24.0 ms / 22.2 MB | 67.1 ms / 75.5 MB | **1.9x faster than Bun, 5.3x faster than Node**, 5.9x less RSS than Node, exact stdout match |
| `rw12_repo_agent_evals_lint` (real TS CLI) | **15.0 ms / 16.1 MB** | 14.0 ms / 15.9 MB | 16.9 ms / 18.2 MB | 66.8 ms / 82.5 MB | **1.1x faster than Bun, 4.5x faster than Node**, 5.1x less RSS than Node, fixed from 0.2.1 SyntaxError |
| `rw14_zlib_multichunk_gunzip` (1 MB stream) | **12.0 ms / 13.2 MB** | 115.8 ms / 13.0 MB | 26.8 ms / 27.1 MB | 47.4 ms / 61.7 MB | **2.2x faster than Bun, 4.0x faster than Node**, 9.7x JIT win, 1,048,576 B round-trip match (diff gz level) |
| `rw13_crypto_aes_cbc_2mb` (AES-256-CBC + HMAC) | **23.7 ms / 20.3 MB** | 23.2 ms / 20.4 MB | 21.0 ms / 24.0 MB | 41.1 ms / 65.2 MB | **1.7x faster than Node**, 3.2x less RSS than Node, exact stdout match |
| `rw08_hono_router` (Hono HTTP router) | 115.8 ms / **16.9 MB** | 113.7 ms / 16.4 MB | 31.1 ms / 41.8 MB | 109.0 ms / 91.2 MB | **2.5x less RSS than Bun, 5.4x less RSS than Node**, exact stdout match |
| `rw10_lodash_cjs` (Lodash CJS ops) | 144.3 ms / **29.7 MB** | 143.2 ms / 29.5 MB | 34.0 ms / 39.2 MB | 57.3 ms / 75.1 MB | **2.5x less RSS than Node**, exact stdout match |
| `rw06_marked_markdown` (Marked 287 KB MD) | 328.2 ms / **50.9 MB** | 329.3 ms / 50.6 MB | 40.1 ms / 43.7 MB | 81.2 ms / 77.2 MB | **13.7x less RSS than 0.2.1** (696.2 MB -> 50.9 MB), 2.7x faster than 0.2.1 (884.4 ms -> 328.2 ms), exact stdout match |
| `rw03_acorn_parse_lodash` (Acorn 546 KB JS) | 588.9 ms / **44.5 MB** | 578.9 ms / 43.4 MB | 39.2 ms / 48.4 MB | 65.8 ms / 75.3 MB | **Lower RSS than both Bun and Node**, exact stdout match |
| `rw05_zod_validate` (10k nested schemas) | 856.4 ms / **44.5 MB** | 829.4 ms / 44.0 MB | 58.7 ms / 59.4 MB | 87.6 ms / 71.5 MB | **Lower RSS than both Bun and Node**, exact stdout match |
| `rw04_prettier_ts` (80 KB TS format) | 2583.4 ms / 229.5 MB | 2414.4 ms / 459.4 MB | 319.3 ms / 147.0 MB | 458.6 ms / 140.5 MB | 2.1x less RSS than 0.2.1 (486.5 MB -> 229.5 MB), Round 2 polymorphic JIT target, exact stdout match |
| `rw02_ts_transpile_api` (`ts.transpileModule`) | 3934.9 ms / 349.4 MB | 3914.0 ms / 348.9 MB | 311.8 ms / 162.7 MB | 331.2 ms / 209.6 MB | **Fixed from 0.2.1 >60s timeout**, Round 2 polymorphic JIT target, exact stdout match |
| `rw01_tsc_opencode_project` (real `tsc --noEmit`) | 26176.7 ms / 2367.0 MB | 33372.2 ms / 1137.6 MB | 1036.2 ms / 603.7 MB | 1223.5 ms / 496.1 MB | **28% faster than 0.2.1** (36.3 s -> 26.2 s), Round 2 polymorphic JIT target, exact stdout match |
| `rw09_ajv_validate` (Ajv JSON schema) | FAIL (JIT stack overflow) | 327.9 ms / **31.5 MB** | 46.6 ms / 46.4 MB | 70.5 ms / 67.8 MB | Passes with `--no-jit` (exact stdout match, lower RSS than Bun and Node), tracked JIT recursion bug |
| `rw07_yaml_pnpm_lock` (multi-doc YAML) | FAIL (`MULTIPLE_DOCS`) | FAIL (`MULTIPLE_DOCS`) | FAIL (`MULTIPLE_DOCS`) | FAIL (`MULTIPLE_DOCS`) | All 4 runtimes reject the multi-doc fixture with identical `YAMLParseError` |

### 16 micro-probes (`01` to `16`, direct-native `0.4.0`, median of 3, 16/16 exact stdout match)

| Probe | Aorta 0.4.0 (ms / MB) | Aorta `--no-jit` (ms / MB) | Bun 1.5.0 (ms / MB) | Node v26.15.1 (ms / MB) | Highlight |
| :--- | ---: | ---: | ---: | ---: | :--- |
| `01_array_hof` | 69.9 ms / **12.7 MB** | 81.6 ms / 12.0 MB | 23.4 ms / 26.6 MB | 48.7 ms / 63.3 MB | 2.1x less RSS than Bun, 5.0x less than Node |
| `02_map_set_churn` | 133.8 ms / 70.2 MB | 129.5 ms / 69.9 MB | 81.8 ms / 68.6 MB | 103.1 ms / 84.4 MB | Lower RSS than Node |
| `03_string_ops` | 89.3 ms / **14.5 MB** | 88.3 ms / 14.1 MB | 19.0 ms / 20.7 MB | 43.4 ms / 63.7 MB | 4.4x less RSS than Node |
| `04_json_large` | **36.7 ms** / 32.8 MB | 35.1 ms / 32.6 MB | 21.0 ms / 23.5 MB | 51.9 ms / 72.8 MB | **1.4x faster than Node**, 2.2x less RSS |
| `05_async_promises` | 61.1 ms / 80.6 MB | 322.3 ms / 81.6 MB | 20.8 ms / 27.2 MB | 54.1 ms / 88.9 MB | 5.3x JIT speedup |
| `06_poly_shapes_class` | 234.2 ms / 52.0 MB | 233.8 ms / 51.7 MB | 30.4 ms / 36.7 MB | 53.0 ms / 75.4 MB | Round 2 inline-cache and JIT target |
| `07_obj_keys_spread` | 72.4 ms / **30.2 MB** | 73.2 ms / 29.9 MB | 25.7 ms / 33.9 MB | 55.1 ms / 80.6 MB | 2.7x less RSS than Node |
| `08_for_of` | 135.1 ms / 50.6 MB | 209.9 ms / 52.1 MB | 34.0 ms / 44.4 MB | 62.2 ms / 79.1 MB | 1.6x JIT speedup |
| `09_try_catch_loop` | **13.8 ms / 9.7 MB** | 380.6 ms / 9.3 MB | 20.1 ms / 20.5 MB | 59.8 ms / 59.1 MB | **1.5x faster than Bun, 4.3x faster than Node**, 27.6x JIT win |
| `10_ts_strip_large` | **27.4 ms** / 29.7 MB | 24.2 ms / 29.4 MB | 19.7 ms / 12.6 MB | 184.2 ms / 107.3 MB | **6.7x faster than Node**, 3.6x less RSS |
| `11_cjs_require_graph` | **15.0 ms / 10.8 MB** | 13.4 ms / 10.7 MB | 25.2 ms / 17.3 MB | 51.1 ms / 60.9 MB | **1.7x faster than Bun, 3.4x faster than Node** |
| `12_buffer_textcodec` | **38.5 ms** / 100.2 MB | 48.4 ms / 100.3 MB | 34.7 ms / 66.6 MB | 55.4 ms / 106.8 MB | **1.4x faster than Node** |
| `13_stream_zlib` | **19.9 ms / 22.2 MB** | 18.8 ms / 22.4 MB | 38.8 ms / 26.4 MB | 52.5 ms / 56.9 MB | **2.0x faster than Bun, 2.6x faster than Node** |
| `14_math_date_url` | 358.2 ms / **11.1 MB** | 359.3 ms / 10.9 MB | 44.7 ms / 37.7 MB | 92.9 ms / 65.5 MB | 3.4x less RSS than Bun, 5.9x less than Node |
| `15_crypto_aes_hmac` | **11.1 ms / 19.0 MB** | 10.5 ms / 19.0 MB | 19.9 ms / 21.2 MB | 44.3 ms / 61.6 MB | **1.8x faster than Bun, 4.0x faster than Node** |
| `16_cold_jit_regression` | **11.8 ms** / 11.5 MB | 11.7 ms / 11.6 MB | 17.1 ms / 10.7 MB | 39.2 ms / 52.4 MB | **1.5x faster than Bun, 3.3x faster than Node** |

### Where Round 2 JIT work is focused

Aorta `0.4.0` already beats both Bun and Node on cold startup, short-lived TypeScript CLIs, streaming `zlib`, `crypto`, CJS module graphs, and peak RSS across most real-world scripts. Multi-second polymorphic compiler and AST workloads (`tsc`, `prettier`, `ts.transpileModule`, and polymorphic class/shape dispatch in `06_poly_shapes_class`) still spend most of their time in the interpreter or megamorphic property paths, and `rw09_ajv_validate` hits a tracked JIT recursion stack-overflow bug (passing cleanly with `--no-jit` in `327.9 ms / 31.5 MB`). Round 2 JIT work targets polymorphic inline caches, deeper call-site inlining, and JIT stack-frame budgeting for these workloads.

---

## Core runtime & memory ledger (Waves 20-22, commit `a6540ec`)

All numbers below are 5-run medians from commit `a6540ec` on Apple M1 (8 cores, 16 GB RAM, macOS 27.2.1) using direct resolved binaries (zero shim overhead) and the release build (`BLOOD_JOBS=2 BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta`).

### Hardware and binary metadata

| Field | Value |
| :--- | :--- |
| **Machine** | Apple M1 · 8 cores · 16.0 GB RAM · `arm64` |
| **OS** | macOS 27.2.1 |
| **Aorta binary** | `15,986,290` bytes (`15.99 MB` / `15.25 MiB`, rounded `16 MB`) |
| **Bun** | `1.5.0` (direct binary) |
| **Node.js** | `v26.15.1` (direct binary) |
| **JavaScriptCore** | `22625.2.8.11.9` (`jsc`) |
| **Express (server suite)** | `express@5.3.0` |

## 1. Direct-binary 10-suite comparison (`bench/node/*.js`)

5-run median wall-clock time via direct subprocess execution. Strict stdout parity verified across Aorta, Bun, and Node.js (`10 / 10`). Aorta sweeps all 10 suites against both Bun and Node.

| Node Benchmark | Aorta (ms) | Bun 1.5 (ms) | Node (ms) | vs Bun 1.5 | vs Node |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `01_startup.js` | 4.88 | 12.38 | 34.61 | **2.54x** | **7.09x** |
| `02_fs_io.js` | 26.08 | 35.21 | 57.12 | **1.35x** | **2.19x** |
| `03_buffer_ops.js` | 9.56 | 18.23 | 46.74 | **1.91x** | **4.89x** |
| `04_path_ops.js` | 18.38 | 39.33 | 144.97 | **2.14x** | **7.89x** |
| `05_crypto_sha256.js` | 15.11 | 23.90 | 50.54 | **1.58x** | **3.35x** |
| `06_zlib_gzip.js` | 6.35 | 17.99 | 57.42 | **2.83x** | **9.04x** |
| `07_url_parse.js` | 21.31 | 38.43 | 90.79 | **1.80x** | **4.26x** |
| `08_events_emit.js` | 5.38 | 21.05 | 52.01 | **3.91x** | **9.66x** |
| `09_json_buffer.js` | 8.45 | 15.21 | 40.05 | **1.80x** | **4.74x** |
| `10_http_loopback.js` | 19.70 | 49.59 | 69.63 | **2.52x** | **3.53x** |
| **Geomean (10 suites)** | | | | **2.14x** | **5.12x** |

## 2. RAM, CPU, and speed vs Node.js v26.15.1

Measured with `tools/bench_vs_node.py --aorta ./target/aorta --runs 5` via `/usr/bin/time -l`. All 10 benchmarks win on wall time, peak RSS, and retired CPU instructions.

| Node Benchmark | Aorta (ms) | Node (ms) | Speedup | Aorta (MB) | Node (MB) | Mem Ratio | Aorta (GIns) | Node (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.37 | 36.02 | **6.71x** | 1.73 | 12.96 | **7.47x** | 0.023 | 0.319 | **13.61x** |
| `02_fs_io` | 28.13 | 59.12 | **2.10x** | 5.36 | 19.11 | **3.57x** | 0.265 | 0.551 | **2.08x** |
| `03_buffer_ops` | 11.28 | 50.21 | **4.45x** | 3.91 | 16.69 | **4.27x** | 0.124 | 0.563 | **4.55x** |
| `04_path_ops` | 20.62 | 153.69 | **7.45x** | 1.94 | 17.39 | **8.98x** | 0.303 | 2.505 | **8.26x** |
| `05_crypto_sha256` | 16.91 | 51.66 | **3.06x** | 3.59 | 18.25 | **5.08x** | 0.079 | 0.461 | **5.83x** |
| `06_zlib_gzip` | 8.24 | 46.08 | **5.59x** | 3.77 | 22.75 | **6.04x** | 0.054 | 0.476 | **8.74x** |
| `07_url_parse` | 19.45 | 81.16 | **4.17x** | 4.30 | 20.97 | **4.88x** | 0.289 | 1.157 | **4.00x** |
| `08_events_emit` | 6.70 | 48.73 | **7.28x** | 1.92 | 15.96 | **8.30x** | 0.033 | 0.605 | **18.11x** |
| `09_json_buffer` | 8.84 | 41.66 | **4.71x** | 4.98 | 15.31 | **3.07x** | 0.074 | 0.408 | **5.51x** |
| `10_http_loopback` | 21.43 | 70.68 | **3.30x** | 6.00 | 18.96 | **3.16x** | 0.130 | 0.583 | **4.47x** |
| **Geomean** | | | **4.55x** | | | **5.12x** | | | **6.29x** |

## 3. vs JavaScriptCore (`jsc`)

Measured with `tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5`. All 10 compute benchmarks win on speed, peak RSS, and retired CPU instructions.

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.57 | 13.65 | **2.45x** | 1.73 | 5.84 | **3.37x** | 0.023 | 0.066 | **2.80x** |
| `02_fib` (`fib(35)`) | 9.64 | 60.89 | **6.31x** | 1.81 | 7.58 | **4.18x** | 0.059 | 0.980 | **16.56x** |
| `03_sieve` (20x100k) | 11.88 | 22.74 | **1.91x** | 2.64 | 24.20 | **9.16x** | 0.066 | 0.184 | **2.80x** |
| `04_mandelbrot` (600x600) | 13.36 | 42.69 | **3.20x** | 1.89 | 9.00 | **4.76x** | 0.084 | 0.244 | **2.90x** |
| `05_int_loop` (50M) | 6.58 | 35.98 | **5.46x** | 1.81 | 8.11 | **4.47x** | 0.040 | 0.339 | **8.51x** |
| `06_prop_ic` (5M) | 8.20 | 20.09 | **2.45x** | 1.88 | 9.17 | **4.89x** | 0.064 | 0.191 | **2.97x** |
| `07_array_ops` (10x200k) | 8.37 | 17.86 | **2.13x** | 4.64 | 17.22 | **3.71x** | 0.058 | 0.177 | **3.04x** |
| `08_json` (30x500 obj) | 7.50 | 15.35 | **2.05x** | 4.20 | 8.52 | **2.03x** | 0.049 | 0.097 | **2.00x** |
| `09_gc_churn` (60x50k) | 7.48 | 18.41 | **2.46x** | 2.27 | 31.88 | **14.07x** | 0.040 | 0.146 | **3.68x** |
| `10_fp_pi` (20M) | 15.52 | 32.94 | **2.12x** | 1.95 | 8.48 | **4.34x** | 0.072 | 0.229 | **3.18x** |
| **Geomean** | | | **2.79x** | | | **4.78x** | | | **3.83x** |

## 4. 36-benchmark public-release showcase (`tools/bench_release.py`)

Measured with `tools/bench_release.py --runs 5` against direct `bun` 1.5.0 and `node` v26.15.1 binaries. Across all 36 benchmarks, Aorta wins **36 / 36** memory comparisons against both Bun and Node, **33 / 36** speed comparisons against Bun, and **35 / 36** against Node.

### Overall showcase summary

| Metric | vs Bun 1.5.0 | vs Node.js v26.15.1 |
| :--- | :--- | :--- |
| **33 script benchmarks (speed geomean)** | **2.08x faster** (32 / 33 wins) | **4.54x faster** (33 / 33 wins) |
| **33 script benchmarks (peak RAM geomean)** | **3.66x less RAM** (33 / 33 wins) | **5.56x less RAM** (33 / 33 wins) |
| **33 script benchmarks (retired CPU insns)** | **2.67x fewer** | **7.42x fewer** |
| **All 36 benchmarks (speed / throughput wins)** | **33 / 36** | **35 / 36** |
| **All 36 benchmarks (memory / RSS wins)** | **36 / 36** | **36 / 36** |

### Startup, native TypeScript, and module graph (6 benchmarks)

| Benchmark | Aorta ms | Bun ms | vs Bun | Node ms | vs Node | Ao MB | Bu MB | No MB | Ao GIns | Bu GIns | No GIns |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_cold_startup` | 6.82 | 14.90 | **2.19x** | 41.60 | **6.10x** | 1.74 | 9.22 | 12.92 | 0.024 | 0.080 | 0.319 |
| `02_native_typescript` | 8.72 | 15.47 | **1.77x** | 66.78 | **7.66x** | 3.75 | 9.22 | 31.11 | 0.051 | 0.089 | 0.582 |
| `03_esm_50_modules` | 9.88 | 16.38 | **1.66x** | 44.38 | **4.49x** | 2.42 | 9.22 | 14.97 | 0.048 | 0.099 | 0.370 |
| `04_require_builtins` | 8.75 | 24.11 | **2.76x** | 45.06 | **5.15x** | 3.64 | 9.22 | 16.52 | 0.034 | 0.141 | 0.405 |
| `05_http_cold_start` | 10.31 | 33.70 | **3.27x** | 66.20 | **6.42x** | 4.67 | 9.22 | 21.03 | 0.049 | 0.179 | 0.543 |
| `express_cold_start` | 60.23 | 65.39 | **1.09x** | 106.68 | **1.77x** | 16.80 | 17.25 | 29.21 | 0.470 | 0.432 | 0.834 |
| **Geomean (6)** | | | **1.99x** | | **4.80x** | | **2.52x** | **4.88x** | | **2.35x** | **8.07x** |

### Web standards, Node.js APIs, and concurrency (18 benchmarks)

| Benchmark | Aorta ms | Bun ms | vs Bun | Node ms | vs Node | Ao MB | Bu MB | No MB | Ao GIns | Bu GIns | No GIns |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_fs_promises` | 18.37 | 29.20 | **1.59x** | 52.68 | **2.87x** | 2.81 | 9.22 | 15.33 | 0.127 | 0.200 | 0.461 |
| `02_fs_sync_io` | 46.34 | 42.36 | 0.91x | 62.30 | **1.34x** | 5.64 | 10.83 | 19.14 | 0.270 | 0.345 | 0.548 |
| `03_stream_pipeline` | 14.84 | 30.78 | **2.07x** | 57.92 | **3.90x** | 4.44 | 19.00 | 23.64 | 0.081 | 0.236 | 0.560 |
| `04_zlib_gzip` | 8.42 | 17.97 | **2.13x** | 45.85 | **5.45x** | 3.78 | 11.92 | 22.82 | 0.054 | 0.118 | 0.477 |
| `05_zlib_brotli` | 7.00 | 17.80 | **2.54x** | 82.69 | **11.81x** | 3.33 | 10.33 | 22.08 | 0.039 | 0.115 | 0.949 |
| `06_crypto_sha256` | 16.97 | 25.87 | **1.52x** | 48.99 | **2.89x** | 3.62 | 9.22 | 18.19 | 0.079 | 0.157 | 0.455 |
| `07_text_codec` | 16.64 | 49.67 | **2.98x** | 73.70 | **4.43x** | 2.55 | 14.42 | 16.42 | 0.142 | 0.571 | 0.879 |
| `08_url_parse` | 20.45 | 34.19 | **1.67x** | 80.71 | **3.95x** | 4.30 | 27.16 | 20.75 | 0.289 | 0.430 | 1.154 |
| `09_buffer_ops` | 12.09 | 20.68 | **1.71x** | 47.53 | **3.93x** | 3.91 | 15.02 | 16.70 | 0.124 | 0.181 | 0.555 |
| `10_path_ops` | 20.54 | 41.52 | **2.02x** | 147.32 | **7.17x** | 1.94 | 22.69 | 17.20 | 0.303 | 0.563 | 2.503 |
| `11_events_emit` | 6.56 | 20.99 | **3.20x** | 46.45 | **7.08x** | 1.92 | 16.17 | 15.92 | 0.033 | 0.215 | 0.601 |
| `12_json_api` | 9.14 | 16.33 | **1.79x** | 40.20 | **4.40x** | 5.02 | 11.11 | 15.44 | 0.074 | 0.123 | 0.403 |
| `13_structured_clone` | 15.00 | 18.18 | **1.21x** | 68.87 | **4.59x** | 3.14 | 13.56 | 15.94 | 0.189 | 0.154 | 0.858 |
| `14_worker_threads` | 11.73 | 29.16 | **2.49x** | 53.87 | **4.59x** | 8.64 | 28.77 | 52.02 | 0.109 | 0.400 | 0.854 |
| `15_spawn_sync` | 51.09 | 61.75 | **1.21x** | 84.77 | **1.66x** | 2.33 | 9.22 | 15.97 | 0.069 | 0.149 | 0.389 |
| `16_wasm_exec` | 5.84 | 14.34 | **2.46x** | 36.34 | **6.22x** | 2.22 | 9.22 | 13.24 | 0.027 | 0.089 | 0.330 |
| `17_ws_chat_broadcast` | 24.79 | 42.81 | **1.73x** | 98.51 | **3.97x** | 5.62 | 12.19 | 48.08 | 0.220 | 0.375 | 1.250 |
| `18_http_loopback` | 21.57 | 47.98 | **2.22x** | 67.33 | **3.12x** | 5.97 | 20.42 | 18.99 | 0.130 | 0.465 | 0.584 |
| **Geomean (18)** | | | **1.88x** | | **4.12x** | | **3.85x** | **5.49x** | | **2.22x** | **6.42x** |

### Core JavaScript engine compute (9 benchmarks)

| Benchmark | Aorta ms | Bun ms | vs Bun | Node ms | vs Node | Ao MB | Bu MB | No MB | Ao GIns | Bu GIns | No GIns |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_fib` | 10.12 | 59.97 | **5.93x** | 125.39 | **12.39x** | 1.80 | 9.22 | 13.02 | 0.059 | 1.069 | 1.758 |
| `02_sieve` | 12.06 | 22.50 | **1.87x** | 46.55 | **3.86x** | 2.66 | 14.41 | 14.52 | 0.066 | 0.198 | 0.502 |
| `03_mandelbrot` | 13.55 | 42.40 | **3.13x** | 58.55 | **4.32x** | 1.88 | 9.22 | 14.64 | 0.084 | 0.262 | 0.478 |
| `04_int_loop` | 6.62 | 36.10 | **5.46x** | 58.75 | **8.88x** | 1.83 | 9.22 | 13.10 | 0.040 | 0.356 | 0.625 |
| `05_prop_ic` | 8.65 | 19.62 | **2.27x** | 41.94 | **4.85x** | 1.88 | 9.22 | 13.24 | 0.064 | 0.205 | 0.453 |
| `06_array_ops` | 8.41 | 16.98 | **2.02x** | 39.95 | **4.75x** | 4.62 | 9.28 | 19.42 | 0.059 | 0.183 | 0.408 |
| `07_json` | 7.35 | 14.56 | **1.98x** | 37.48 | **5.10x** | 4.17 | 9.22 | 15.19 | 0.049 | 0.102 | 0.361 |
| `08_gc_churn` | 7.74 | 17.76 | **2.29x** | 40.26 | **5.20x** | 2.28 | 14.69 | 17.19 | 0.040 | 0.151 | 0.419 |
| `09_fp_pi` | 15.48 | 25.05 | **1.62x** | 46.46 | **3.00x** | 1.97 | 9.22 | 15.42 | 0.072 | 0.250 | 0.524 |
| **Geomean (9)** | | | **2.65x** | | **5.31x** | | **4.25x** | **6.23x** | | **4.21x** | **9.39x** |

### Sustained HTTP/1.1 servers (3 benchmarks, `c=16`, `d=2.5s` keep-alive)

| Server Benchmark | Runtime | Req/sec | vs Aorta | p50 ms | p99 ms | RSS MB | RAM Ratio | Errs |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `http_hello` | **aorta** | **124,669** | 1.00x | 0.11 | 0.27 | **11.5** | 1.00x | 0 |
| `http_hello` | bun | 107,068 | Aorta **1.16x** | 0.13 | 0.31 | 69.0 | **6.00x less** | 0 |
| `http_hello` | node | 67,428 | Aorta **1.85x** | 0.21 | 0.63 | 89.5 | **7.78x less** | 0 |
| `http_json` | **aorta** | **101,380** | 1.00x | 0.14 | 0.42 | **11.8** | 1.00x | 0 |
| `http_json` | bun | 102,588 | Aorta 0.99x | 0.14 | 0.38 | 68.5 | **5.81x less** | 0 |
| `http_json` | node | 81,588 | Aorta **1.24x** | 0.18 | 0.40 | 90.2 | **7.64x less** | 0 |
| `express_hello` | **aorta** | **27,378** | 1.00x | 0.52 | 1.26 | **39.4** | 1.00x | 0 |
| `express_hello` | bun | 68,630 | Aorta 0.40x | 0.20 | 0.56 | 90.6 | **2.30x less** | 0 |
| `express_hello` | node | 39,796 | Aorta 0.69x | 0.34 | 1.09 | 106.3 | **2.70x less** | 0 |

## Reproducing locally

Measure direct-native cold startup and package manager installs using the installed Mach-O or ELF binary directly (not an npm JS wrapper):

```sh
# Direct-native cold startup (median of 5 via /usr/bin/time -l on macOS)
for i in 1 2 3 4 5; do /usr/bin/time -l aorta -e '1+1'; done

# Warm frozen-lockfile install on aorta/site (aorta.lock)
cd site && /usr/bin/time -l aorta install --frozen-lockfile
```

To reproduce the Waves 20-22 core runtime and compliance suites from source, build the optimized Apple Silicon binary first and run any script in `tools/`:

```sh
BLOOD_JOBS=2 BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta

# Head-to-head vs Node.js (speed, peak RSS, retired CPU instructions)
python3 tools/bench_vs_node.py --aorta ./target/aorta --runs 5

# Head-to-head vs JavaScriptCore (speed, peak RSS, retired CPU instructions)
python3 tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5

# Full 36-benchmark public release suite vs Bun and Node.js (JSON, Markdown, HTML report)
python3 tools/bench_release.py --runs 5

# Compliance runners
python3 tools/v8_runner.py --binary ./target/aorta --suite standard --jobs 6 --timeout 4
python3 tools/node_runner.py --binary ./target/aorta --suite http --jobs 6 --timeout 20
```
