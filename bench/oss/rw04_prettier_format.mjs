
import fs from "node:fs";
import prettier from "prettier";

const raw = fs.readFileSync(new URL("./.fixtures/10_ts_strip_large.ts", import.meta.url), "utf8").slice(0, 80000);
const cut = raw.lastIndexOf("\nexport interface ");
const sample = raw.slice(0, cut);
const formatted = await prettier.format(sample, { parser: "typescript", semi: true, singleQuote: false });
console.log(sample.length, formatted.length);
