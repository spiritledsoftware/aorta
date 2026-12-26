---
title: Benchmarks
description: Full Apple Silicon benchmark tables comparing Aorta against Bun 1.5.0, Node.js v26.15.1, and JavaScriptCore, plus reproduction commands.
---

Every benchmark runs the exact same script across runtimes and verifies identical stdout before recording timings. All numbers below are 5-run medians on Apple Silicon using the release binary (`BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta`).

## vs Bun 1.5.0 & Node.js (direct binaries, zero shim overhead)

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
| **Geomean (10 benches)** | | | | **1.66x** | **3.95x** |

## RAM, CPU & speed vs Node.js v26.15.1

Measured with `tools/bench_vs_node.py --aorta ./target/aorta --runs 5`. All 10 benchmarks win on wall time, peak RSS, and retired CPU instructions.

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
| **Geomean** | | | **3.55x** | | | **4.65x** | | | **4.43x** |

## vs JavaScriptCore (`jsc`)

Measured with `tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5`. All 10 compute benchmarks win on speed, peak RSS, and retired CPU instructions.

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 5.64 | 13.04 | **2.31x** | 1.80 | 5.80 | **3.23x** | 0.024 | 0.066 | **2.71x** |
| `02_fib` (`fib(35)`) | 9.88 | 60.82 | **6.16x** | 1.88 | 7.53 | **4.02x** | 0.060 | 0.980 | **16.33x** |
| `03_sieve` (20x100k) | 11.97 | 23.07 | **1.93x** | 2.73 | 24.20 | **8.85x** | 0.066 | 0.184 | **2.78x** |
| `04_mandelbrot` (600x600) | 13.38 | 42.59 | **3.18x** | 1.98 | 9.00 | **4.53x** | 0.085 | 0.244 | **2.87x** |
| `05_int_loop` (50M) | 6.70 | 35.87 | **5.35x** | 1.89 | 8.09 | **4.28x** | 0.041 | 0.339 | **8.34x** |
| `06_prop_ic` (5M) | 8.06 | 19.91 | **2.47x** | 1.94 | 9.08 | **4.68x** | 0.065 | 0.192 | **2.94x** |
| `07_array_ops` (10x200k) | 8.20 | 17.83 | **2.17x** | 4.67 | 17.13 | **3.67x** | 0.059 | 0.178 | **3.03x** |
| `08_json` (30x500 obj) | 7.47 | 15.23 | **2.04x** | 4.03 | 8.42 | **2.09x** | 0.051 | 0.097 | **1.89x** |
| `09_gc_churn` (60x50k) | 7.60 | 19.10 | **2.51x** | 2.34 | 31.86 | **13.59x** | 0.041 | 0.146 | **3.60x** |
| `10_fp_pi` (20M) | 15.65 | 32.27 | **2.06x** | 2.09 | 8.48 | **4.05x** | 0.073 | 0.229 | **3.13x** |
| **Geomean** | | | **2.77x** | | | **4.62x** | | | **3.76x** |

## Reproducing locally

Build the optimized Apple Silicon binary first, then run any of the benchmark or compliance scripts in `tools/`:

```sh
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta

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
