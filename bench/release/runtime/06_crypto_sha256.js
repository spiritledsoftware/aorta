// 06_crypto_sha256.js — SHA-256 + HMAC-SHA256 hashing throughput (5,000 x 4KB)
const crypto = require("node:crypto");
const data = Buffer.alloc(4096, 0x42);
const key = Buffer.from("super-secret-hmac-key-for-aorta");
let last = "";
for (let i = 0; i < 5000; i++) {
  last = crypto.createHash("sha256").update(data).digest("hex");
}
const mac = crypto.createHmac("sha256", key).update(data).digest("hex");
console.log(last.slice(0, 16) + ":" + mac.slice(0, 16));
