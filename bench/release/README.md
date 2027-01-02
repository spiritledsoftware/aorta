# Aorta Public-Release Benchmark Suite

Reproducible, apples-to-apples benchmark suite comparing **Aorta** head-to-head against **Bun** and **Node.js** across four categories modeled on [bun.sh](https://bun.sh/) and [`oven-sh/bun/bench`](https://github.com/oven-sh/bun/tree/main/bench):

1. **Startup, Native TypeScript & Module Graph (`bench/release/startup/`)**
   - Empty process boot (`01_cold_startup.js`)
   - Zero-config native TypeScript execution (`02_native_typescript.ts` — erasable TS running without flags on Aorta, Bun, and Node 26)
   - 50-file ES Module dependency graph cold boot (`03_esm_50_modules.mjs`)
   - Cold-loading 15 core `node:*` built-in modules (`04_require_builtins.cjs`)
   - Cold-starting a real `node:http` JSON server to first HTTP `200 OK` (`05_http_cold_start.mjs`)
   - *(Optional)* Cold-starting unmodified **Express 5.3.0** to first `200 OK` (`bench/release/servers/express_cold_start.mjs`)
2. **Web Standards, Node.js APIs & Concurrency (`bench/release/runtime/`)**
   - Async `fs/promises`, sync `fs`, streaming `fs -> gzip -> gunzip -> sha256` pipeline, `zlib` gzip & brotli, `crypto` SHA-256 + HMAC, `TextEncoder`/`TextDecoder` (Unicode + emoji), WHATWG `URL`/`URLSearchParams`, `Buffer`, `path`, `EventEmitter`, `JSON`, `structuredClone`, 4 real OS `worker_threads`, `child_process.spawnSync`, `WebAssembly.instantiate`, RFC 6455 WebSocket chat room broadcast (16 closed-loop clients, 6,400 delivered messages), and HTTP/1.1 loopback
3. **Core JavaScript Engine Compute (`bench/release/compute/`)**
   - `fib(35)`, Sieve of Eratosthenes, Mandelbrot 600×600, 50M integer loop, 5M property IC, dense array ops, JSON engine, GC churn, and Leibniz Pi
4. **Sustained HTTP/1.1 Servers (`bench/release/servers/`)**
   - `node:http` Hello World (`http_hello.mjs`), `node:http` JSON API (`http_json.mjs`), and *(optional)* unmodified **Express 5.3.0** (`express_hello.mjs`), driven by the self-contained zero-dependency C HTTP/1.1 keep-alive load generator ([tools/http_load.c](../../tools/http_load.c))

## Running

```sh
# 1. Build Aorta release binary (Apple Silicon / native CPU + ThinLTO)
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta

# 2. (Optional) Install Express 5.3.0 to include the Express cold-start & throughput benchmarks
(cd bench/release/servers && npm install)   # or: bun install

# 3. Run the complete public-release benchmark suite (5-run medians)
python3 tools/bench_release.py --runs 5
```

## Methodology & Fairness

- **Direct binaries:** `tools/bench_release.py` resolves real executable paths (bypassing `mise`/`nvm` shims) so shim latency never skews startup times.
- **Strict output parity:** Every script benchmark verifies identical `stdout` across Aorta, Bun, and Node.js before counting results.
- **Three dimensions:** Reports median **wall time (ms)** (or **req/s** + p50/p99 latency for servers), **peak memory footprint (MB)**, and **retired CPU instructions (GIns)** via `/usr/bin/time -l` (macOS) or `/usr/bin/time -v` (Linux).
- **Generated artifacts:** Every run outputs structured JSON (`bench/results/latest.json`), GitHub-flavored Markdown tables (`bench/results/README_TABLES.md`), and an interactive visual report (`bench/results/report.html`).
