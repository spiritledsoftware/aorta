
let msum = 0;
for (let i = 1; i <= 1500000; i++) {
  msum += Math.sqrt(i) + Math.floor(Math.sin(i * 0.001) * 100) + Math.imul(i, 2654435761) * 1e-10;
}
let dlen = 0;
const base = 1700000000000;
for (let i = 0; i < 40000; i++) {
  dlen += new Date(base + i * 1000).toISOString().length;
}
let ulen = 0;
for (let i = 0; i < 40000; i++) {
  const u = new URL("https://api.example.com:8443/v2/items/" + i + "?sort=asc&limit=50#top");
  ulen += u.hostname.length + u.pathname.length + u.searchParams.get("limit").length;
}
console.log(Math.round(msum), dlen, ulen);
