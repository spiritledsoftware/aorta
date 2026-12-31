'use strict';

// Deterministic, self-contained PGO training workload for Aorta.
// Exercises the full engine surface without network access or external dependencies.

const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');

let checksum = 0;
function mix(v) {
  checksum = (Math.imul(checksum ^ (v | 0), 2654435761) + 1013904223) | 0;
}

// ---------------------------------------------------------------------------
// 1. Lexer / parser / compiler on generated JavaScript source
// ---------------------------------------------------------------------------
function parserWork() {
  let body = '';
  for (let i = 0; i < 70; i++) {
    body +=
      'function f' + i + '(a, b) { const x = a + ' + i + '; if (x > b) return x * 2; return x - b; }\n';
  }
  body += 'return f1(2, 3) + f59(7, 1) + f69(4, 9);\n';
  let acc = 0;
  for (let r = 0; r < 35; r++) {
    const fn = new Function('a', body);
    acc = (acc + fn(r) + fn(r + 1) + fn(r + 2)) | 0;
  }
  return acc;
}

// ---------------------------------------------------------------------------
// 2. Shapes / inline caches (monomorphic, polymorphic, megamorphic, classes,
//    prototypes, getters/setters, dictionary-mode churn)
// ---------------------------------------------------------------------------
function icWork() {
  class Base {
    constructor(v) {
      this.v = v;
    }
    get doubled() {
      return this.v * 2;
    }
    set shifted(x) {
      this.v = (x + 3) | 0;
    }
    bump(d) {
      this.v = (this.v + d) | 0;
      return this.v;
    }
  }
  class A extends Base {
    constructor(v) {
      super(v);
      this.a = (v + 1) | 0;
    }
  }
  class B extends Base {
    constructor(v) {
      super(v);
      this.b = (v + 2) | 0;
      this.c = 3;
    }
  }
  class Mono {
    constructor(x) {
      this.x = x | 0;
      this.y = (x + 2) | 0;
    }
  }
  const mono = new Mono(7);
  let acc = 0;
  for (let i = 0; i < 30000; i++) {
    mono.x = (mono.x + i) | 0;
    mono.y = (mono.y ^ mono.x) | 0;
    acc = (acc + mono.x + mono.y) | 0;
  }

  const poly = [new A(3), new B(4)];
  for (let i = 0; i < 20000; i++) {
    const o = poly[i & 1];
    acc = (acc + o.bump(1) + o.doubled) | 0;
    if (i & 1) acc = (acc + o.a) | 0;
    else acc = (acc + o.b + o.c) | 0;
  }
  poly[0].shifted = 9;
  acc = (acc + poly[0].v) | 0;

  // Megamorphic object shapes (12 distinct layouts).
  const mega = [];
  const shapes = [
    function S0(v) { this.p0 = v; },
    function S1(v) { this.p0 = v; this.p1 = 1; },
    function S2(v) { this.p2 = 2; this.p0 = v; },
    function S3(v) { this.p0 = v; this.p1 = 1; this.p3 = 3; },
    function S4(v) { this.q = v; this.r = 4; },
    function S5(v) { this.a = v; this.b = 5; this.c = 6; },
    function S6(v) { this.x = v; this.y = 7; this.z = 8; this.w = 9; },
    function S7(v) { this.k0 = 0; this.k1 = v; this.k2 = 2; },
    function S8(v) { this.m0 = v; this.m1 = 1; this.m2 = 2; this.m3 = 3; },
    function S9(v) { this.n = v; },
    function S10(v) { this.p0 = v; this.extra = 10; this.more = 11; },
    function S11(v) { this.v = v; this.w = 12; },
  ];
  for (let i = 0; i < 12; i++) {
    for (let j = 0; j < 40; j++) mega.push(new shapes[i](j));
  }
  for (let i = 0; i < 12000; i++) {
    const o = mega[i % mega.length];
    o.p0 = (o.p0 + 1) | 0;
    acc = (acc + (o.p0 | 0) + (o.x | 0) + (o.n | 0) + (o.q | 0)) | 0;
  }

  // Prototype chain + getters.
  const proto1 = { g: 11, get combo() { return (this.v | 0) + this.g; } };
  const proto2 = Object.create(proto1);
  proto2.h = 13;
  for (let i = 0; i < 20; i++) {
    const o = Object.create(proto2);
    o.v = i;
    acc = (acc + o.combo + o.h + o.g) | 0;
  }

  // Dictionary-mode add/delete churn.
  const dict = {};
  for (let i = 0; i < 400; i++) dict['d' + i] = i;
  for (let i = 0; i < 400; i += 2) delete dict['d' + i];
  for (let i = 0; i < 400; i += 4) dict['d' + i] = i * 2;
  for (const k in dict) acc = (acc + (dict[k] | 0)) | 0;
  return acc;
}

// ---------------------------------------------------------------------------
// 3. Arrays & TypedArrays
// ---------------------------------------------------------------------------
function arrayWork() {
  const n = 40000;
  const smi = new Array(n);
  for (let i = 0; i < n; i++) smi[i] = (i * 17 + 3) & 0x3ffff;
  let acc = 0;
  for (let r = 0; r < 4; r++) {
    for (let i = 0; i < n; i++) acc = (acc + smi[i]) | 0;
  }
  const mapped = smi.map((x) => (x + 1) | 0);
  const filtered = mapped.filter((x) => (x & 3) === 0);
  acc = (acc + filtered.reduce((a, b) => (a + b) | 0, 0)) | 0;
  const sorted = filtered.slice(0, 1500).sort((a, b) => a - b);
  acc = (acc + sorted[0] + sorted[sorted.length - 1]) | 0;

  const dbl = new Array(16000);
  for (let i = 0; i < dbl.length; i++) dbl[i] = i * 0.5 - 3.25;
  let ds = 0.0;
  for (let i = 0; i < dbl.length; i++) ds += dbl[i];
  acc = (acc + (ds | 0)) | 0;

  const i32 = new Int32Array(32768);
  const f64 = new Float64Array(16384);
  const u8 = new Uint8Array(65536);
  for (let r = 0; r < 6; r++) {
    for (let i = 0; i < i32.length; i++) i32[i] = (i * (r + 3)) | 0;
    for (let i = 0; i < f64.length; i++) f64[i] = (i + r) * 0.25;
    for (let i = 0; i < u8.length; i++) u8[i] = (i + r) & 255;
    let t = 0;
    for (let i = 0; i < i32.length; i++) t = (t + i32[i]) | 0;
    for (let i = 0; i < f64.length; i++) t = (t + (f64[i] | 0)) | 0;
    for (let i = 0; i < u8.length; i++) t = (t + u8[i]) | 0;
    acc = (acc + t) | 0;
  }
  const sub = i32.subarray(100, 1100);
  const sortedTyped = sub.slice().sort();
  acc = (acc + sortedTyped[0] + sortedTyped[sortedTyped.length - 1]) | 0;

  const ab = new ArrayBuffer(128);
  const dv = new DataView(ab);
  dv.setInt32(0, 0x12345678, true);
  dv.setUint32(4, 0xdeadbeef, false);
  dv.setFloat64(8, Math.PI, true);
  dv.setInt16(16, -1234, true);
  acc = (acc + dv.getInt32(0, true) + dv.getUint32(4, false) + (dv.getFloat64(8, true) | 0) + dv.getInt16(16, true)) | 0;
  return acc;
}

// ---------------------------------------------------------------------------
// 4. Closures & GC churn (nursery + surviving old-gen graph)
// ---------------------------------------------------------------------------
function gcWork() {
  let acc = 0;
  const keep = [];
  for (let i = 0; i < 3500; i++) {
    const o = { i, j: i * 2, s: 'v' + (i & 63) };
    const inner = (x) => ((x + o.i) ^ o.j) | 0;
    acc = (acc + inner(i & 7)) | 0;
    if ((i & 15) === 0) keep.push(o);
  }
  for (let r = 0; r < 260; r++) {
    const arr = new Array(200);
    for (let j = 0; j < 200; j++) arr[j] = { a: j, b: j + r, c: [j, j + 1] };
    acc = (acc + arr[r % 200].c[1]) | 0;
  }
  // Surviving linked structures promote into old gen and exercise major/incremental GC.
  for (let r = 0; r < 180; r++) {
    let head = null;
    for (let j = 0; j < 120; j++) {
      head = { next: head, val: (j + r) | 0, arr: [j, j + 1, j + 2] };
    }
    if ((r & 7) === 0) keep.push(head);
    acc = (acc + head.val) | 0;
  }
  for (let i = 0; i < keep.length; i++) {
    const k = keep[i];
    if (k && typeof k === 'object') acc = (acc + ((k.j | 0) + (k.val | 0))) | 0;
  }
  return acc;
}

// ---------------------------------------------------------------------------
// 5. Strings & UTF-16 slicing (ASCII + CJK + emoji)
// ---------------------------------------------------------------------------
function stringWork() {
  const ascii = 'The quick brown fox jumps over the lazy dog. '.repeat(64);
  let utf = '';
  for (let i = 0; i < 160; i++) utf += '中文テスト😀🚀' + (i % 10);
  let acc = 0;
  for (let r = 0; r < 900; r++) {
    const a = ascii.slice((r * 7) % 120, 840 + (r % 200));
    const b = utf.slice((r * 3) % 32, 36 + (r % 24));
    acc = (acc + a.length + b.length) | 0;
    if (a.indexOf('fox') >= 0) acc = (acc + 1) | 0;
    if (b.indexOf('中') >= 0) acc = (acc + 2) | 0;
    acc = (acc + b.charCodeAt(0) + (b.codePointAt(1) || 0)) | 0;
    const parts = a.split(' ');
    acc = (acc + parts.length) | 0;
  }
  const joined = ascii.slice(0, 511) + ':' + utf.slice(0, 127) + ':' + ascii.slice(512, 1023);
  const replaced = joined.replace(/fox/g, 'cat').replace('中文', '言語');
  const upper = replaced.slice(0, 4096).toUpperCase().trim();
  const split = upper.split(' ');
  acc = (acc + replaced.length + upper.length + split.length + (replaced.lastIndexOf('cat') | 0)) | 0;
  if (upper.startsWith('THE QUICK') && upper.endsWith('DOG.')) acc = (acc + 3) | 0;
  const cps = 'a😀b中🚀cテスト';
  let cpSum = 0;
  for (const ch of cps) {
    const cp = ch.codePointAt(0) || 0;
    cpSum = ((cpSum * 33 + cp) & 0x7fffffff) | 0;
  }
  acc = (acc + cpSum + cps.substring(2, 7).length + cps.substr(1, 5).length) | 0;
  return acc;
}

// ---------------------------------------------------------------------------
// 6. JSON.parse / JSON.stringify
// ---------------------------------------------------------------------------
function jsonWork() {
  const records = [];
  for (let i = 0; i < 400; i++) {
    records.push({
      id: i,
      name: 'item_' + i,
      active: (i & 1) === 0,
      score: i * 1.25,
      tags: ['alpha', 'beta', 'gamma'],
      nested: { x: i, y: [i, i + 1, i + 2] },
    });
  }
  let acc = 0;
  for (let r = 0; r < 12; r++) {
    const text = JSON.stringify({ records, meta: { r, ok: true } });
    const parsed = JSON.parse(text);
    acc = (acc + parsed.records.length + parsed.meta.r) | 0;
    for (let i = 0; i < parsed.records.length; i += 25) {
      acc = (acc + parsed.records[i].id + parsed.records[i].tags.length) | 0;
    }
  }
  return acc;
}

// ---------------------------------------------------------------------------
// 7. RegExp (alternation, groups, global replace, Unicode)
// ---------------------------------------------------------------------------
function regexpWork() {
  const tokenRe = /([A-Za-z_][A-Za-z0-9_]*)|(\d+(?:\.\d+)?)|("[^"]*")|([+\-*\/=<>!&|]+)|(\s+)/g;
  const doc = 'function foo_12(a, b) { return a + 42 * b / 3; } var s = "quoted";\n'.repeat(64);
  let tokens = 0;
  let acc = 0;
  for (let r = 0; r < 24; r++) {
    tokenRe.lastIndex = 0;
    let m;
    while ((m = tokenRe.exec(doc)) !== null) {
      tokens++;
      if (m[1] !== undefined) acc = (acc + m[1].length) | 0;
      else if (m[2] !== undefined) acc = (acc ^ (m[2].length * 7)) | 0;
      if (tokenRe.lastIndex === m.index) tokenRe.lastIndex++;
    }
    const replaced = doc.replace(/(\d+)/g, (x) => '(' + x + ')');
    acc = (acc + replaced.length) | 0;
  }
  const uniRe = /(😀|🚀)|([\u4e00-\u9fff]+)|([A-Za-z]+)/gu;
  const uniText = 'alpha 中文😀 beta テスト🚀 gamma 日本語'.repeat(30);
  uniRe.lastIndex = 0;
  let um;
  let ucount = 0;
  while ((um = uniRe.exec(uniText)) !== null) {
    ucount++;
    acc = (acc + (um[0].length | 0)) | 0;
    if (uniRe.lastIndex === um.index) uniRe.lastIndex++;
  }
  const named = /(?<word>[A-Za-z]+)-(\d+)/g;
  const matched = 'abc-123 def-456'.replace(named, (all, w, n) => w.toUpperCase() + ':' + n);
  acc = (acc + matched.length + ucount + tokens) | 0;
  return acc;
}

// ---------------------------------------------------------------------------
// 7b. Floating-point kernels (Mandelbrot + Leibniz series)
// ---------------------------------------------------------------------------
function floatWork() {
  let sum = 0;
  for (let y = 0; y < 96; y++) {
    const ci = (2.0 * y) / 96 - 1.0;
    for (let x = 0; x < 96; x++) {
      const cr = (2.0 * x) / 96 - 1.5;
      let zr = 0.0;
      let zi = 0.0;
      let iter = 0;
      while (iter < 50) {
        const tr = zr * zr - zi * zi + cr;
        const ti = 2.0 * zr * zi + ci;
        zr = tr;
        zi = ti;
        if (zr * zr + zi * zi > 4.0) break;
        iter++;
      }
      if (iter === 50) sum++;
    }
  }
  let pi = 3.0;
  let sign = 1.0;
  for (let i = 2.0; i < 300002.0; i += 2.0) {
    pi += sign * (4.0 / (i * (i + 1.0) * (i + 2.0)));
    sign = -sign;
  }
  return (sum + Math.round(pi * 1000000000.0)) | 0;
}

// ---------------------------------------------------------------------------
// 8. Map & Set (SwissTable insert/lookup/delete churn)
// ---------------------------------------------------------------------------
function collectionsWork() {
  const m = new Map();
  const s = new Set();
  let acc = 0;
  for (let r = 0; r < 24; r++) {
    for (let i = 0; i < 900; i++) {
      const k = 'k' + ((i * 37 + r) % 620);
      m.set(k, i);
      s.add(k);
      if ((i & 3) === 0) m.delete(k);
      if ((i & 7) === 1) s.delete(k);
    }
    for (const entry of m) acc = (acc + entry[1] + entry[0].length) | 0;
    for (const k of s) {
      if ((k.length & 1) === 0) acc = (acc + 1) | 0;
    }
    m.clear();
    s.clear();
  }
  const objMap = new Map();
  for (let i = 0; i < 1500; i++) objMap.set({ id: i }, i * 2);
  for (const kv of objMap) acc = (acc + kv[0].id + kv[1]) | 0;
  const numSet = new Set();
  for (let i = 0; i < 4000; i++) numSet.add(i % 1700);
  for (let i = 0; i < 4000; i += 3) numSet.delete(i % 1700);
  for (const v of numSet) acc = (acc + v) | 0;
  return acc;
}

// ---------------------------------------------------------------------------
// 9. Promise / async / await / microtasks
// ---------------------------------------------------------------------------
async function asyncWork() {
  let acc = 0;
  async function step(n) {
    await Promise.resolve(n);
    if (n <= 0) return 0;
    return n + (await step(n - 1));
  }
  for (let r = 0; r < 8; r++) {
    const vals = await Promise.all([
      Promise.resolve(r),
      Promise.resolve(r + 1),
      new Promise((resolve) => queueMicrotask(() => resolve(r + 2))),
    ]);
    acc += vals[0] + vals[1] + vals[2];
    acc += await step(18);
  }
  let chain = Promise.resolve(0);
  for (let i = 0; i < 16; i++) chain = chain.then((v) => v + i);
  acc += await chain;
  return acc;
}

// ---------------------------------------------------------------------------
// 10. Date / URL / Error stack / Node built-ins (fs, path, Buffer, process)
// ---------------------------------------------------------------------------
function nodeWork() {
  const buf = Buffer.from('aorta-pgo-training-' + 'x'.repeat(32), 'utf8');
  const b64 = buf.toString('base64');
  const hex = buf.toString('hex');
  const back = Buffer.from(b64, 'base64');
  const concat = Buffer.concat([buf, back, Buffer.from(hex, 'hex')]);
  let acc = concat.length;
  for (let i = 0; i < concat.length; i += 7) acc = (acc + concat[i]) | 0;

  let dateLen = 0;
  for (let i = 0; i < 120; i++) {
    const d = new Date(1700000000000 + i * 86400000);
    dateLen = (dateLen + d.toISOString().length + d.toISOString().slice(0, 10).length) | 0;
  }
  let urlLen = 0;
  for (let i = 0; i < 120; i++) {
    const u = new URL('https://api.example.com:8443/v2/items/' + i + '?sort=asc&limit=50#top');
    urlLen = (urlLen + u.hostname.length + u.pathname.length + (u.searchParams.get('limit') || '').length) | 0;
  }

  let errLen = 0;
  for (let i = 0; i < 24; i++) {
    const e = new Error('boom ' + i);
    errLen = (errLen + (e.stack ? e.stack.length : 0)) | 0;
  }

  const tmpFile = path.join(os.tmpdir(), 'aorta-pgo-' + process.pid + '.tmp');
  let fsLen = 0;
  try {
    fs.writeFileSync(tmpFile, concat.toString('utf8'));
    fsLen += fs.existsSync(tmpFile) ? 1 : 0;
    fsLen += fs.statSync(tmpFile).size;
    const readBack = fs.readFileSync(tmpFile, 'utf8');
    fsLen += readBack.length;
  } catch (e) {
    fsLen = -1;
  } finally {
    try {
      fs.unlinkSync(tmpFile);
    } catch (_) {
      // Already removed or never created.
    }
  }
  const cwdLen = process.cwd().length;
  const envLen = (process.env.PATH || '').length + (process.env.PATH ? 1 : 0);
  const hrtime = process.hrtime.bigint();
  const rss = process.memoryUsage().rss;
  acc = (acc + dateLen + urlLen + errLen + fsLen + cwdLen + envLen) | 0;
  acc = (acc + (rss > 0 ? 1 : 0) + process.platform.length + process.version.length + (hrtime > 0n ? 1 : 0)) | 0;
  return acc;
}

function syncWork() {
  mix(parserWork());
  mix(icWork());
  mix(arrayWork());
  mix(gcWork());
  mix(stringWork());
  mix(jsonWork());
  mix(regexpWork());
  mix(collectionsWork());
  mix(nodeWork());
  mix(floatWork());
  return checksum;
}

syncWork();
syncWork();
asyncWork()
  .then((v) => {
    mix(v);
    console.log('pgo_workload', checksum);
  })
  .catch((e) => {
    console.error(e && e.stack ? e.stack : String(e));
    process.exit(1);
  });
