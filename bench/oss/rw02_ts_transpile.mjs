
import fs from "node:fs";
import ts from "typescript";

const src = fs.readFileSync(new URL("./.fixtures/10_ts_strip_large.ts", import.meta.url), "utf8").slice(0, 220000);
// trim to clean function boundary
const cut = src.lastIndexOf("\nexport interface ");
const cleanSrc = src.slice(0, cut) + "\nexport const DONE: number = 42;\n";
const sf = ts.createSourceFile("bench.ts", cleanSrc, ts.ScriptTarget.ES2022, true);
let nodes = 0;
function visit(n) { nodes++; ts.forEachChild(n, visit); }
visit(sf);
const out = ts.transpileModule(cleanSrc, { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.ESNext } });
console.log(cleanSrc.length, nodes, out.outputText.length);
