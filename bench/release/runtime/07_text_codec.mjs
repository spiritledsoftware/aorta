// 07_text_codec.mjs — Web Standard TextEncoder + TextDecoder UTF-8 roundtrip (modeled on oven-sh/bun/bench/snippets/text-encoder.mjs)
const enc = new TextEncoder();
const dec = new TextDecoder();
const str = "Hello Aorta & Bun! Café naïve résumé 🚀 ".repeat(250);
let total = 0;
for (let i = 0; i < 3000; i++) {
  const u8 = enc.encode(str);
  const out = dec.decode(u8);
  total += out.length;
}
console.log(total);
