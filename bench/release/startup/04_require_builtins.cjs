// 04_require_builtins.cjs — cold-loading 15 core node:* built-in modules (modeled on oven-sh/bun/bench/snippets/require-builtins.mjs)
const mods = [
  "node:fs",
  "node:path",
  "node:os",
  "node:url",
  "node:events",
  "node:stream",
  "node:buffer",
  "node:util",
  "node:crypto",
  "node:zlib",
  "node:http",
  "node:https",
  "node:tls",
  "node:net",
  "node:dns",
];
let loaded = 0;
for (const m of mods) {
  if (require(m)) loaded++;
}
console.log(loaded);
