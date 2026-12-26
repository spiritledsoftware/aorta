// 08_url_parse.js — WHATWG URL & URLSearchParams parsing (50,000 parses, modeled on oven-sh/bun/bench/snippets/url.mjs)
let sum = 0;
for (let i = 0; i < 50000; i++) {
  const u = new URL(
    "https://user:pass@api.example.com:8443/v1/items/" +
      (i & 255) +
      "?a=1&b=hello%20world&c=" +
      i +
      "#sec"
  );
  sum = (sum + u.hostname.length + u.pathname.length + u.searchParams.get("b").length) | 0;
}
console.log(sum);
