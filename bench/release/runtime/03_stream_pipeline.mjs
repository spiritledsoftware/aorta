// 03_stream_pipeline.mjs — streaming fs -> gzip -> gunzip -> sha256 pipeline (~3.5MB)
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import zlib from "node:zlib";
import crypto from "node:crypto";
import { pipeline } from "node:stream/promises";

const f = path.join(os.tmpdir(), "aorta_rel_stream_" + process.pid + "_" + Date.now() + ".dat");
const chunk = Buffer.from("The quick brown fox jumps over the lazy dog 0123456789\n".repeat(1024));
const fd = fs.openSync(f, "w");
for (let i = 0; i < 64; i++) fs.writeSync(fd, chunk);
fs.closeSync(fd);

const hash = crypto.createHash("sha256");
await pipeline(fs.createReadStream(f), zlib.createGzip(), zlib.createGunzip(), hash);
fs.unlinkSync(f);
console.log(hash.digest("hex").slice(0, 16));
