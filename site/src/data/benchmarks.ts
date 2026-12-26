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

// 5-run median, direct binaries, zero shim overhead (Apple Silicon)
export const BUN_NODE_BENCHMARKS: BunNodeRow[] = [
  { name: "01_startup.js", aortaMs: 3.8, bunMs: 11.91, nodeMs: 35.72, vsBun: "3.13x", vsNode: "9.40x", aortaWinsBun: true },
  { name: "02_fs_io.js", aortaMs: 31.14, bunMs: 37.71, nodeMs: 58.4, vsBun: "1.21x", vsNode: "1.88x", aortaWinsBun: true },
  { name: "03_buffer_ops.js", aortaMs: 21.15, bunMs: 19.24, nodeMs: 51.08, vsBun: "0.91x", vsNode: "2.42x", aortaWinsBun: false },
  { name: "04_path_ops.js", aortaMs: 34.41, bunMs: 43.18, nodeMs: 154.88, vsBun: "1.25x", vsNode: "4.50x", aortaWinsBun: true },
  { name: "05_crypto_sha256.js", aortaMs: 18.46, bunMs: 26.84, nodeMs: 48.67, vsBun: "1.45x", vsNode: "2.64x", aortaWinsBun: true },
  { name: "06_zlib_gzip.js", aortaMs: 6.94, bunMs: 17.51, nodeMs: 46.18, vsBun: "2.53x", vsNode: "6.66x", aortaWinsBun: true },
  { name: "07_url_parse.js", aortaMs: 27.24, bunMs: 34.67, nodeMs: 80.87, vsBun: "1.27x", vsNode: "2.97x", aortaWinsBun: true },
  { name: "08_events_emit.js", aortaMs: 5.58, bunMs: 20.79, nodeMs: 64.73, vsBun: "3.73x", vsNode: "11.60x", aortaWinsBun: true },
  { name: "09_json_buffer.js", aortaMs: 9.71, bunMs: 17.45, nodeMs: 48.39, vsBun: "1.80x", vsNode: "4.98x", aortaWinsBun: true },
  { name: "10_http_loopback.js", aortaMs: 43.82, bunMs: 52.48, nodeMs: 69.88, vsBun: "1.20x", vsNode: "1.59x", aortaWinsBun: true },
];

// tools/bench_vs_node.py --aorta ./target/aorta --runs 5 (vs Node.js v26.15.1)
export const NODE_RESOURCE_BENCHMARKS: NodeResourceRow[] = [
  { name: "01_startup", aortaMs: 7.46, nodeMs: 43.87, speedup: "5.88x", aortaMb: 1.8, nodeMb: 12.92, memRatio: "7.19x", aortaGins: 0.024, nodeGins: 0.322, cpuRatio: "13.46x" },
  { name: "02_fs_io", aortaMs: 33.32, nodeMs: 67.69, speedup: "2.03x", aortaMb: 7.19, nodeMb: 19.3, memRatio: "2.68x", aortaGins: 0.272, nodeGins: 0.558, cpuRatio: "2.05x" },
  { name: "03_buffer_ops", aortaMs: 24.2, nodeMs: 55.73, speedup: "2.30x", aortaMb: 3.05, nodeMb: 16.67, memRatio: "5.47x", aortaGins: 0.284, nodeGins: 0.562, cpuRatio: "1.98x" },
  { name: "04_path_ops", aortaMs: 35.95, nodeMs: 155.87, speedup: "4.34x", aortaMb: 1.98, nodeMb: 17.31, memRatio: "8.72x", aortaGins: 0.625, nodeGins: 2.508, cpuRatio: "4.01x" },
  { name: "05_crypto_sha256", aortaMs: 20.21, nodeMs: 54.45, speedup: "2.69x", aortaMb: 5.39, nodeMb: 18.21, memRatio: "3.38x", aortaGins: 0.104, nodeGins: 0.463, cpuRatio: "4.44x" },
  { name: "06_zlib_gzip", aortaMs: 12.44, nodeMs: 56.26, speedup: "4.52x", aortaMb: 4.67, nodeMb: 22.86, memRatio: "4.89x", aortaGins: 0.061, nodeGins: 0.479, cpuRatio: "7.89x" },
  { name: "07_url_parse", aortaMs: 27.77, nodeMs: 94.33, speedup: "3.40x", aortaMb: 4.08, nodeMb: 20.91, memRatio: "5.13x", aortaGins: 0.447, nodeGins: 1.165, cpuRatio: "2.60x" },
  { name: "08_events_emit", aortaMs: 7.2, nodeMs: 51.64, speedup: "7.17x", aortaMb: 1.94, nodeMb: 15.88, memRatio: "8.19x", aortaGins: 0.034, nodeGins: 0.606, cpuRatio: "17.77x" },
  { name: "09_json_buffer", aortaMs: 10.0, nodeMs: 44.92, speedup: "4.49x", aortaMb: 5.13, nodeMb: 15.41, memRatio: "3.01x", aortaGins: 0.083, nodeGins: 0.407, cpuRatio: "4.89x" },
  { name: "10_http_loopback", aortaMs: 40.67, nodeMs: 81.66, speedup: "2.01x", aortaMb: 7.86, nodeMb: 19.17, memRatio: "2.44x", aortaGins: 0.345, nodeGins: 0.585, cpuRatio: "1.70x" },
];

// tools/bench_vs_jsc.py --aorta ./target/aorta --runs 5
export const JSC_BENCHMARKS: JscRow[] = [
  { name: "01_startup", detail: "cold launch", aortaMs: 5.64, jscMs: 13.04, speedup: "2.31x", aortaMb: 1.8, jscMb: 5.8, memRatio: "3.23x", aortaGins: 0.024, jscGins: 0.066, cpuRatio: "2.71x" },
  { name: "02_fib", detail: "fib(35)", aortaMs: 9.88, jscMs: 60.82, speedup: "6.16x", aortaMb: 1.88, jscMb: 7.53, memRatio: "4.02x", aortaGins: 0.06, jscGins: 0.98, cpuRatio: "16.33x" },
  { name: "03_sieve", detail: "20x100k", aortaMs: 11.97, jscMs: 23.07, speedup: "1.93x", aortaMb: 2.73, jscMb: 24.2, memRatio: "8.85x", aortaGins: 0.066, jscGins: 0.184, cpuRatio: "2.78x" },
  { name: "04_mandelbrot", detail: "600x600", aortaMs: 13.38, jscMs: 42.59, speedup: "3.18x", aortaMb: 1.98, jscMb: 9.0, memRatio: "4.53x", aortaGins: 0.085, jscGins: 0.244, cpuRatio: "2.87x" },
  { name: "05_int_loop", detail: "50M iter", aortaMs: 6.7, jscMs: 35.87, speedup: "5.35x", aortaMb: 1.89, jscMb: 8.09, memRatio: "4.28x", aortaGins: 0.041, jscGins: 0.339, cpuRatio: "8.34x" },
  { name: "06_prop_ic", detail: "5M lookup", aortaMs: 8.06, jscMs: 19.91, speedup: "2.47x", aortaMb: 1.94, jscMb: 9.08, memRatio: "4.68x", aortaGins: 0.065, jscGins: 0.192, cpuRatio: "2.94x" },
  { name: "07_array_ops", detail: "10x200k", aortaMs: 8.2, jscMs: 17.83, speedup: "2.17x", aortaMb: 4.67, jscMb: 17.13, memRatio: "3.67x", aortaGins: 0.059, jscGins: 0.178, cpuRatio: "3.03x" },
  { name: "08_json", detail: "30x500 obj", aortaMs: 7.47, jscMs: 15.23, speedup: "2.04x", aortaMb: 4.03, jscMb: 8.42, memRatio: "2.09x", aortaGins: 0.051, jscGins: 0.097, cpuRatio: "1.89x" },
  { name: "09_gc_churn", detail: "60x50k", aortaMs: 7.6, jscMs: 19.1, speedup: "2.51x", aortaMb: 2.34, jscMb: 31.86, memRatio: "13.59x", aortaGins: 0.041, jscGins: 0.146, cpuRatio: "3.60x" },
  { name: "10_fp_pi", detail: "20M iter", aortaMs: 15.65, jscMs: 32.27, speedup: "2.06x", aortaMb: 2.09, jscMb: 8.48, memRatio: "4.05x", aortaGins: 0.073, jscGins: 0.229, cpuRatio: "3.13x" },
];
