
import fs from "node:fs";
import * as acorn from "acorn";

const lodashSrc = fs.readFileSync(new URL("./node_modules/lodash/lodash.js", import.meta.url), "utf8");
const ast = acorn.parse(lodashSrc, { ecmaVersion: 2022, sourceType: "script" });
console.log(lodashSrc.length, ast.body.length, ast.end);
