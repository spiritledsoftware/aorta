// 14_worker_threads.cjs — 4 real OS threads hashing 6,000 x 4KB SHA-256 blocks in parallel
const { Worker, isMainThread, workerData, parentPort } = require("node:worker_threads");
const crypto = require("node:crypto");

if (isMainThread) {
  const N = 4;
  Promise.all(
    Array.from(
      { length: N },
      (_, idx) =>
        new Promise((resolve, reject) => {
          const w = new Worker(__filename, { workerData: { idx, iters: 1500 } });
          w.on("message", resolve);
          w.on("error", reject);
        })
    )
  ).then((results) => {
    console.log(results.sort().join(",").slice(0, 48));
  });
} else {
  const buf = Buffer.alloc(4096, 0x30 + workerData.idx);
  let last = "";
  for (let i = 0; i < workerData.iters; i++) {
    last = crypto.createHash("sha256").update(buf).digest("hex");
  }
  parentPort.postMessage(workerData.idx + ":" + last.slice(0, 8));
}
