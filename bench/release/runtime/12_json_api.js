// 12_json_api.js — JSON.stringify -> Buffer -> JSON.parse structured API payload
const items = [];
for (let i = 0; i < 400; i++) {
  items.push({ id: i, name: "record_" + i, ok: (i & 1) === 0, val: i * 1.25 });
}
let total = 0;
for (let r = 0; r < 50; r++) {
  const buf = Buffer.from(JSON.stringify(items), "utf8");
  const parsed = JSON.parse(buf.toString("utf8"));
  total += parsed.length;
}
console.log(total);
