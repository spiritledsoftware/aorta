// 02_fs_io.js — synchronous file write + 2,000 small reads + large 4MB read/write
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');

const dir = os.tmpdir();
const smallFile = path.join(dir, 'aorta_bench_small.txt');
const bigFile = path.join(dir, 'aorta_bench_big.bin');

fs.writeFileSync(smallFile, 'hello world from aorta runtime benchmark!\n');
let total = 0;
for (let i = 0; i < 2000; i++) {
  total += fs.readFileSync(smallFile, 'utf8').length;
}
const payload = Buffer.alloc(1024 * 1024, 65);
for (let i = 0; i < 4; i++) {
  fs.writeFileSync(bigFile, payload);
  total += fs.readFileSync(bigFile).length;
}
fs.unlinkSync(smallFile);
fs.unlinkSync(bigFile);
console.log(total);
