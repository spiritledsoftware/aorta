// 04_zlib_gzip.js — gzipSync + gunzipSync roundtrip throughput (40 x 96KB)
const zlib = require("node:zlib");
const text = "Aorta high-pressure JavaScript runtime in Blood! ".repeat(2000);
const input = Buffer.from(text);
let total = 0;
for (let i = 0; i < 40; i++) {
  const gz = zlib.gzipSync(input);
  const out = zlib.gunzipSync(gz);
  total += out.length;
}
console.log(total);
