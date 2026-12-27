export interface RealWorldRow {
  name: string;
  detail: string;
  aortaMs: number;
  aortaMb: number;
  bunMs: number | null;
  bunMb: number | null;
  nodeMs: number | null;
  nodeMb: number | null;
  vsBun: string;
  vsNode: string;
  aortaWinsBun: boolean;
}

export interface ReleaseBreakthrough {
  workload: string;
  metric: string;
  detail: string;
}

export interface BunNodeRow {
  name: string;
  aortaMs: number;
  bunMs: number;
  nodeMs: number;
  vsBun: string;
  vsNode: string;
  aortaWinsBun: boolean;
}

export interface NodeResourceRow {
  name: string;
  aortaMs: number;
  nodeMs: number;
  speedup: string;
  aortaMb: number;
  nodeMb: number;
  memRatio: string;
  aortaGins: number;
  nodeGins: number;
  cpuRatio: string;
}

export interface JscRow {
  name: string;
  detail: string;
  aortaMs: number;
  jscMs: number;
  speedup: string;
  aortaMb: number;
  jscMb: number;
  memRatio: string;
  aortaGins: number;
  jscGins: number;
  cpuRatio: string;
}

export interface ShowcaseServerRow {
  name: string;
  detail: string;
  aortaRps: number;
  bunRps: number;
  nodeRps: number;
  aortaP50Ms: number;
  aortaRssMb: number;
  bunRssMb: number;
  nodeRssMb: number;
  ramVsBun: string;
  ramVsNode: string;
}

export interface ShowcaseHighlight {
  category: string;
  detail: string;
  vsBunSpeed: string;
  vsNodeSpeed: string;
  vsBunRam: string;
  vsNodeRam: string;
  winsNote: string;
}

// Verified direct-native v0.4.0 (Mach-O arm64, zero Node wrapper), Apple M1 16 GB, macOS 27.2.1
// Median of 3 runs via /usr/bin/time -l (median of 5 for cold startup) vs Bun 1.5.0 and Node v26.15.1
export const REAL_WORLD_BENCHMARKS: RealWorldRow[] = [
  {
    name: "Cold startup (-e 1+1)",
    detail: "med of 5, direct native",
    aortaMs: 5.67,
    aortaMb: 5.53,
    bunMs: 13.03,
    bunMb: 9.14,
    nodeMs: 36.27,
    nodeMb: 48.91,
    vsBun: "2.3x",
    vsNode: "6.4x",
    aortaWinsBun: true,
  },
  {
    name: "skills check-refs",
    detail: "real TS CLI",
    aortaMs: 12.7,
    aortaMb: 12.8,
    bunMs: 24.0,
    bunMb: 22.2,
    nodeMs: 67.1,
    nodeMb: 75.5,
    vsBun: "1.9x",
    vsNode: "5.3x",
    aortaWinsBun: true,
  },
  {
    name: "agent-evals lint",
    detail: "real TS CLI",
    aortaMs: 15.0,
    aortaMb: 16.1,
    bunMs: 16.9,
    bunMb: 18.2,
    nodeMs: 66.8,
    nodeMb: 82.5,
    vsBun: "1.1x",
    vsNode: "4.5x",
    aortaWinsBun: true,
  },
  {
    name: "zlib multi-chunk stream",
    detail: "1 MB, 9.7x JIT win",
    aortaMs: 12.0,
    aortaMb: 13.2,
    bunMs: 26.8,
    bunMb: 27.1,
    nodeMs: 47.4,
    nodeMb: 61.7,
    vsBun: "2.2x",
    vsNode: "4.0x",
    aortaWinsBun: true,
  },
  {
    name: "crypto AES-256-CBC + HMAC",
    detail: "2 MB, 3.2x less RSS vs Node",
    aortaMs: 23.7,
    aortaMb: 20.3,
    bunMs: 21.0,
    bunMb: 24.0,
    nodeMs: 41.1,
    nodeMb: 65.2,
    vsBun: "0.89x",
    vsNode: "1.7x",
    aortaWinsBun: false,
  },
  {
    name: "15_crypto_aes_hmac",
    detail: "crypto micro-probe",
    aortaMs: 11.1,
    aortaMb: 19.0,
    bunMs: 19.9,
    bunMb: 21.2,
    nodeMs: 44.3,
    nodeMb: 61.6,
    vsBun: "1.8x",
    vsNode: "4.0x",
    aortaWinsBun: true,
  },
  {
    name: "aorta install --frozen-lockfile",
    detail: "aorta/site warm (aorta.lock)",
    aortaMs: 11.3,
    aortaMb: 7.0,
    bunMs: null,
    bunMb: null,
    nodeMs: null,
    nodeMb: null,
    vsBun: "Built-in PM",
    vsNode: "Built-in PM",
    aortaWinsBun: true,
  },
];

export const V040_BREAKTHROUGHS: ReleaseBreakthrough[] = [
  {
    workload: "marked (287 KB Markdown)",
    metric: "13.7x less RSS, 2.7x faster",
    detail: "696.2 MB -> 50.9 MB RSS and 884.4 ms -> 328.2 ms from v0.2.1 to v0.4.0",
  },
  {
    workload: "ts.transpileModule",
    metric: ">60s timeout -> 3.93 s",
    detail: "Fixed from v0.2.1 timeout to 3934.9 ms / 349.4 MB with exact stdout parity",
  },
  {
    workload: "tsc --noEmit (opencode project)",
    metric: "28% faster",
    detail: "36.3 s -> 26.2 s (26176.7 ms) with exact stdout parity",
  },
];

// Verified Waves 20-22 (a6540ec), 5-run median, direct binaries, zero shim overhead
// Apple M1 8-core / 16 GB, macOS 27.2.1, Bun 1.5.0, Node.js v26.15.1
export const BUN_NODE_BENCHMARKS: BunNodeRow[] = [
  { name: "01_startup.js", aortaMs: 4.88, bunMs: 12.38, nodeMs: 34.61, vsBun: "2.54x", vsNode: "7.09x", aortaWinsBun: true },
  { name: "02_fs_io.js", aortaMs: 26.08, bunMs: 35.21, nodeMs: 57.12, vsBun: "1.35x", vsNode: "2.19x", aortaWinsBun: true },
  { name: "03_buffer_ops.js", aortaMs: 9.56, bunMs: 18.23, nodeMs: 46.74, vsBun: "1.91x", vsNode: "4.89x", aortaWinsBun: true },
  { name: "04_path_ops.js", aortaMs: 18.38, bunMs: 39.33, nodeMs: 144.97, vsBun: "2.14x", vsNode: "7.89x", aortaWinsBun: true },
  { name: "05_crypto_sha256.js", aortaMs: 15.11, bunMs: 23.9, nodeMs: 50.54, vsBun: "1.58x", vsNode: "3.35x", aortaWinsBun: true },
  { name: "06_zlib_gzip.js", aortaMs: 6.35, bunMs: 17.99, nodeMs: 57.42, vsBun: "2.83x", vsNode: "9.04x", aortaWinsBun: true },
  { name: "07_url_parse.js", aortaMs: 21.31, bunMs: 38.43, nodeMs: 90.79, vsBun: "1.80x", vsNode: "4.26x", aortaWinsBun: true },
  { name: "08_events_emit.js", aortaMs: 5.38, bunMs: 21.05, nodeMs: 52.01, vsBun: "3.91x", vsNode: "9.66x", aortaWinsBun: true },
  { name: "09_json_buffer.js", aortaMs: 8.45, bunMs: 15.21, nodeMs: 40.05, vsBun: "1.80x", vsNode: "4.74x", aortaWinsBun: true },
  { name: "10_http_loopback.js", aortaMs: 19.7, bunMs: 49.59, nodeMs: 69.63, vsBun: "2.52x", vsNode: "3.53x", aortaWinsBun: true },
];

// tools/bench_vs_node.py --aorta ./target/aorta --runs 5 (vs Node.js v26.15.1)
export const NODE_RESOURCE_BENCHMARKS: NodeResourceRow[] = [
  { name: "01_startup", aortaMs: 5.37, nodeMs: 36.02, speedup: "6.71x", aortaMb: 1.73, nodeMb: 12.96, memRatio: "7.47x", aortaGins: 0.023, nodeGins: 0.319, cpuRatio: "13.61x" },
  { name: "02_fs_io", aortaMs: 28.13, nodeMs: 59.12, speedup: "2.10x", aortaMb: 5.36, nodeMb: 19.11, memRatio: "3.57x", aortaGins: 0.265, nodeGins: 0.551, cpuRatio: "2.08x" },
  { name: "03_buffer_ops", aortaMs: 11.28, nodeMs: 50.21, speedup: "4.45x", aortaMb: 3.91, nodeMb: 16.69, memRatio: "4.27x", aortaGins: 0.124, nodeGins: 0.563, cpuRatio: "4.55x" },
  { name: "04_path_ops", aortaMs: 20.62, nodeMs: 153.69, speedup: "7.45x", aortaMb: 1.94, nodeMb: 17.39, memRatio: "8.98x", aortaGins: 0.303, nodeGins: 2.505, cpuRatio: "8.26x" },
  { name: "05_crypto_sha256", aortaMs: 16.91, nodeMs: 51.66, speedup: "3.06x", aortaMb: 3.59, nodeMb: 18.25, memRatio: "5.08x", aortaGins: 0.079, nodeGins: 0.461, cpuRatio: "5.83x" },
  { name: "06_zlib_gzip", aortaMs: 8.24, nodeMs: 46.08, speedup: "5.59x", aortaMb: 3.77, nodeMb: 22.75, memRatio: "6.04x", aortaGins: 0.054, nodeGins: 0.476, cpuRatio: "8.74x" },
  { name: "07_url_parse", aortaMs: 19.45, nodeMs: 81.16, speedup: "4.17x", aortaMb: 4.3, nodeMb: 20.97, memRatio: "4.88x", aortaGins: 0.289, nodeGins: 1.157, cpuRatio: "4.00x" },
  { name: "08_events_emit", aortaMs: 6.7, nodeMs: 48.73, speedup: "7.28x", aortaMb: 1.92, nodeMb: 15.96, memRatio: "8.30x", aortaGins: 0.033, nodeGins: 0.605, cpuRatio: "18.11x" },
  { name: "09_json_buffer", aortaMs: 8.84, nodeMs: 41.66, speedup: "4.71x", aortaMb: 4.98, nodeMb: 15.31, memRatio: "3.07x", aortaGins: 0.074, nodeGins: 0.408, cpuRatio: "5.51x" },
  { name: "10_http_loopback", aortaMs: 21.43, nodeMs: 70.68, speedup: "3.30x", aortaMb: 6.0, nodeMb: 18.96, memRatio: "3.16x", aortaGins: 0.13, nodeGins: 0.583, cpuRatio: "4.47x" },
];

// tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5
export const JSC_BENCHMARKS: JscRow[] = [
  { name: "01_startup", detail: "cold launch", aortaMs: 5.57, jscMs: 13.65, speedup: "2.45x", aortaMb: 1.73, jscMb: 5.84, memRatio: "3.37x", aortaGins: 0.023, jscGins: 0.066, cpuRatio: "2.80x" },
  { name: "02_fib", detail: "fib(35)", aortaMs: 9.64, jscMs: 60.89, speedup: "6.31x", aortaMb: 1.81, jscMb: 7.58, memRatio: "4.18x", aortaGins: 0.059, jscGins: 0.98, cpuRatio: "16.56x" },
  { name: "03_sieve", detail: "20x100k", aortaMs: 11.88, jscMs: 22.74, speedup: "1.91x", aortaMb: 2.64, jscMb: 24.2, memRatio: "9.16x", aortaGins: 0.066, jscGins: 0.184, cpuRatio: "2.80x" },
  { name: "04_mandelbrot", detail: "600x600", aortaMs: 13.36, jscMs: 42.69, speedup: "3.20x", aortaMb: 1.89, jscMb: 9.0, memRatio: "4.76x", aortaGins: 0.084, jscGins: 0.244, cpuRatio: "2.90x" },
  { name: "05_int_loop", detail: "50M iter", aortaMs: 6.58, jscMs: 35.98, speedup: "5.46x", aortaMb: 1.81, jscMb: 8.11, memRatio: "4.47x", aortaGins: 0.04, jscGins: 0.339, cpuRatio: "8.51x" },
  { name: "06_prop_ic", detail: "5M lookup", aortaMs: 8.2, jscMs: 20.09, speedup: "2.45x", aortaMb: 1.88, jscMb: 9.17, memRatio: "4.89x", aortaGins: 0.064, jscGins: 0.191, cpuRatio: "2.97x" },
  { name: "07_array_ops", detail: "10x200k", aortaMs: 8.37, jscMs: 17.86, speedup: "2.13x", aortaMb: 4.64, jscMb: 17.22, memRatio: "3.71x", aortaGins: 0.058, jscGins: 0.177, cpuRatio: "3.04x" },
  { name: "08_json", detail: "30x500 obj", aortaMs: 7.5, jscMs: 15.35, speedup: "2.05x", aortaMb: 4.2, jscMb: 8.52, memRatio: "2.03x", aortaGins: 0.049, jscGins: 0.097, cpuRatio: "2.00x" },
  { name: "09_gc_churn", detail: "60x50k", aortaMs: 7.48, jscMs: 18.41, speedup: "2.46x", aortaMb: 2.27, jscMb: 31.88, memRatio: "14.07x", aortaGins: 0.04, jscGins: 0.146, cpuRatio: "3.68x" },
  { name: "10_fp_pi", detail: "20M iter", aortaMs: 15.52, jscMs: 32.94, speedup: "2.12x", aortaMb: 1.95, jscMb: 8.48, memRatio: "4.34x", aortaGins: 0.072, jscGins: 0.229, cpuRatio: "3.18x" },
];

// tools/bench_release.py --runs 5 (36-benchmark Public-Release Showcase)
export const SHOWCASE_SERVERS: ShowcaseServerRow[] = [
  {
    name: "http_hello",
    detail: "node:http text (c=16, 2.5s)",
    aortaRps: 124669,
    bunRps: 107068,
    nodeRps: 67428,
    aortaP50Ms: 0.11,
    aortaRssMb: 11.5,
    bunRssMb: 69.0,
    nodeRssMb: 89.5,
    ramVsBun: "6.00x",
    ramVsNode: "7.78x",
  },
  {
    name: "http_json",
    detail: "node:http JSON API (c=16, 2.5s)",
    aortaRps: 101380,
    bunRps: 102588,
    nodeRps: 81588,
    aortaP50Ms: 0.14,
    aortaRssMb: 11.8,
    bunRssMb: 68.5,
    nodeRssMb: 90.2,
    ramVsBun: "5.81x",
    ramVsNode: "7.64x",
  },
  {
    name: "express_hello",
    detail: "Express 5.3.0 (c=16, 2.5s)",
    aortaRps: 27378,
    bunRps: 68630,
    nodeRps: 39796,
    aortaP50Ms: 0.52,
    aortaRssMb: 39.4,
    bunRssMb: 90.6,
    nodeRssMb: 106.3,
    ramVsBun: "2.30x",
    ramVsNode: "2.70x",
  },
];

export const SHOWCASE_HIGHLIGHTS: ShowcaseHighlight[] = [
  {
    category: "Startup, TS & Modules",
    detail: "6 suites incl. Express 5.3 cold start (16.80 MB)",
    vsBunSpeed: "1.99x",
    vsNodeSpeed: "4.80x",
    vsBunRam: "2.52x",
    vsNodeRam: "4.88x",
    winsNote: "6 / 6 speed & RAM",
  },
  {
    category: "Web, Node & Concurrency",
    detail: "18 suites: streams, zlib, Wasm JIT, workers, WS",
    vsBunSpeed: "1.88x",
    vsNodeSpeed: "4.12x",
    vsBunRam: "3.85x",
    vsNodeRam: "5.49x",
    winsNote: "17 / 18 vs Bun · 18 / 18 RAM",
  },
  {
    category: "Core JS Compute",
    detail: "9 suites: fib, sieve, Mandelbrot, JSON, GC churn",
    vsBunSpeed: "2.65x",
    vsNodeSpeed: "5.31x",
    vsBunRam: "4.25x",
    vsNodeRam: "6.23x",
    winsNote: "9 / 9 speed & RAM",
  },
];
