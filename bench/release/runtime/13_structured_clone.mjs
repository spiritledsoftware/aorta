// 13_structured_clone.mjs — Web Standard structuredClone on nested objects + Map + Uint8Array (modeled on oven-sh/bun/bench/snippets/structuredClone.mjs)
const sample = {
  id: 42,
  name: "aorta",
  tags: ["js", "ts", "wasm", "node"],
  meta: {
    nested: true,
    counts: [1, 2, 3, 4, 5, 6, 7, 8],
    map: new Map([
      ["a", 1],
      ["b", 2],
    ]),
  },
  buf: new Uint8Array(64),
};
let total = 0;
for (let i = 0; i < 15000; i++) {
  const c = structuredClone(sample);
  total += c.tags.length + c.buf.length;
}
console.log(total);
