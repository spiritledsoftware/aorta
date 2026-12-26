// 05_zlib_brotli.mjs — brotliCompressSync + brotliDecompressSync roundtrip (modeled on oven-sh/bun/bench/snippets/node-zlib-brotli.mjs)
import zlib from "node:zlib";

const input = Buffer.from("Aorta high-pressure JavaScript runtime in pure Blood! ".repeat(1500));
let total = 0;
for (let i = 0; i < 20; i++) {
  const c = zlib.brotliCompressSync(input);
  const d = zlib.brotliDecompressSync(c);
  total += d.length;
}
console.log(total);
