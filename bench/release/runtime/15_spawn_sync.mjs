// 15_spawn_sync.mjs — child_process.spawnSync('/bin/echo', ['hi']) x 40 (modeled on oven-sh/bun/bench/snippets/spawn.node.mjs)
import { spawnSync } from "node:child_process";

let bytes = 0;
for (let i = 0; i < 40; i++) {
  const r = spawnSync("/bin/echo", ["hi"], { encoding: "buffer" });
  bytes += r.stdout.length;
}
console.log(bytes);
