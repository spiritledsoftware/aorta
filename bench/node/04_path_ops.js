// 04_path_ops.js — 200,000 path.join / normalize / resolve / basename / extname ops
const path = require('node:path');
let sum = 0;
for (let i = 0; i < 200000; i++) {
  const p = path.join('/usr/local', 'share/../bin', 'sub', 'file_' + (i & 63) + '.tar.gz');
  sum = (sum + p.length + path.basename(p).length + path.extname(p).length) | 0;
}
console.log(sum);
