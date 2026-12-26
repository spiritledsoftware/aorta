// 01_fs_promises.mjs — async node:fs/promises (100 file writes + concurrent Promise.all reads)
import fsp from "node:fs/promises";
import os from "node:os";
import path from "node:path";

const dir = path.join(os.tmpdir(), "aorta_rel_fsp_" + process.pid + "_" + Date.now());
await fsp.mkdir(dir, { recursive: true });

const files = [];
for (let i = 0; i < 100; i++) {
  const p = path.join(dir, `f_${i}.txt`);
  files.push(p);
  await fsp.writeFile(p, "hello aorta async fs benchmark " + i);
}

const contents = await Promise.all(files.map((p) => fsp.readFile(p, "utf8")));
let total = 0;
for (let i = 0; i < contents.length; i++) total += contents[i].length;

await fsp.rm(dir, { recursive: true, force: true });
console.log(total);
