// 02_fs_sync_io.js — synchronous file write + 2,000 small reads + 4 x 1MB write/read
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");

const dir = os.tmpdir();
const tag = process.pid + "_" + Date.now();
const smallFile = path.join(dir, "aorta_rel_small_" + tag + ".txt");
const bigFile = path.join(dir, "aorta_rel_big_" + tag + ".bin");

fs.writeFileSync(smallFile, "hello world from aorta runtime benchmark!\n");
let total = 0;
for (let i = 0; i < 2000; i++) {
  total += fs.readFileSync(smallFile, "utf8").length;
}
const payload = Buffer.alloc(1024 * 1024, 65);
for (let i = 0; i < 4; i++) {
  fs.writeFileSync(bigFile, payload);
  total += fs.readFileSync(bigFile).length;
}
fs.unlinkSync(smallFile);
fs.unlinkSync(bigFile);
console.log(total);
