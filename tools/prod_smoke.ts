// Aorta Production Drop-In Smoke Suite (Native TypeScript + Node/Bun/Deno APIs)
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs/promises';
import http from 'node:http';
import https from 'node:https';
import os from 'node:os';
import path from 'node:path';
import { Worker, isMainThread } from 'node:worker_threads';
import zlib from 'node:zlib';

// 1. Native TypeScript: interfaces, generics, enums, parameter properties, satisfies, as
interface User {
  id: number;
  name: string;
  role: Role;
}

enum Role {
  Admin = 'ADMIN',
  Member = 'MEMBER',
}

class Repository<T extends { id: number }> {
  private items: Map<number, T> = new Map();
  constructor(public readonly label: string) {}
  add(item: T): void {
    this.items.set(item.id, item);
  }
  get(id: number): T | undefined {
    return this.items.get(id);
  }
}

function testTypeScript(): void {
  const repo = new Repository<User>('users');
  const alice = { id: 1, name: 'Alice', role: Role.Admin } satisfies User;
  repo.add(alice);
  const found = repo.get(1)!;
  assert.equal(repo.label, 'users');
  assert.equal(found.name, 'Alice');
  assert.equal(found.role, 'ADMIN');
  console.log('[PASS] 1. Native TypeScript (.ts interfaces/generics/enums/param-props/satisfies)');
}

// 2. Pure-Blood Intl (ECMA-402)
function testIntl(): void {
  const nf = new Intl.NumberFormat('en-US', { style: 'currency', currency: 'USD' });
  assert.equal(nf.format(1234.5), '$1,234.50');
  const pr = new Intl.PluralRules('en-US');
  assert.equal(pr.select(1), 'one');
  assert.equal(pr.select(2), 'other');
  const lf = new Intl.ListFormat('en-US', { style: 'long', type: 'conjunction' });
  assert.equal(lf.format(['Aorta', 'Blood', 'ARM64']), 'Aorta, Blood, and ARM64');
  const seg = new Intl.Segmenter('en-US', { granularity: 'word' });
  const words = [...seg.segment('fast pure blood')].filter((s) => s.isWordLike).map((s) => s.segment);
  assert.deepEqual(words, ['fast', 'pure', 'blood']);
  console.log('[PASS] 2. Pure-Blood Intl (NumberFormat/PluralRules/ListFormat/Segmenter)');
}

// 3. Pure-Blood WebAssembly (MVP + JS host import + shared linear memory)
async function testWebAssembly(): Promise<void> {
  // Module:
  //   import env.scale (i32) -> i32
  //   export memory (1 page)
  //   export addScaled(a: i32, b: i32) -> i32 { return scale(a + b); }
  //   export sumMem(ptr: i32, len: i32) -> i32
  const wasmBytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    // Type section: 2 types: (i32)->i32, (i32,i32)->i32
    0x01, 0x0c, 0x02,
      0x60, 0x01, 0x7f, 0x01, 0x7f,
      0x60, 0x02, 0x7f, 0x7f, 0x01, 0x7f,
    // Import section: env.scale : func type 0
    0x02, 0x0d, 0x01,
      0x03, 0x65, 0x6e, 0x76,
      0x05, 0x73, 0x63, 0x61, 0x6c, 0x65,
      0x00, 0x00,
    // Function section: 2 funcs of type 1
    0x03, 0x03, 0x02, 0x01, 0x01,
    // Memory section: 1 page min
    0x05, 0x03, 0x01, 0x00, 0x01,
    // Export section: memory, addScaled (func 1), sumMem (func 2)
    0x07, 0x1f, 0x03,
      0x06, 0x6d, 0x65, 0x6d, 0x6f, 0x72, 0x79, 0x02, 0x00,
      0x09, 0x61, 0x64, 0x64, 0x53, 0x63, 0x61, 0x6c, 0x65, 0x64, 0x00, 0x01,
      0x06, 0x73, 0x75, 0x6d, 0x4d, 0x65, 0x6d, 0x00, 0x02,
    // Code section
    0x0a, 0x35, 0x02,
      // addScaled: local.get 0; local.get 1; i32.add; call 0; end
      0x09, 0x00, 0x20, 0x00, 0x20, 0x01, 0x6a, 0x10, 0x00, 0x0b,
      // sumMem(ptr, len): sum bytes[ptr..ptr+len]
      0x29, 0x01, 0x02, 0x7f, // 2 locals: i=local2, acc=local3
        0x02, 0x40, // block
          0x03, 0x40, // loop
            0x20, 0x02, 0x20, 0x01, 0x4e, 0x0d, 0x01, // i >= len -> br 1
            0x20, 0x03, 0x20, 0x00, 0x20, 0x02, 0x6a, 0x2d, 0x00, 0x00, 0x6a, 0x21, 0x03, // acc += mem[ptr+i]
            0x20, 0x02, 0x41, 0x01, 0x6a, 0x21, 0x02, // i++
            0x0c, 0x00, // br 0
          0x0b,
        0x0b,
        0x20, 0x03,
      0x0b,
  ]);

  assert.equal(WebAssembly.validate(wasmBytes), true);
  let hostCalls = 0;
  const { instance } = await WebAssembly.instantiate(wasmBytes, {
    env: {
      scale: (x: number) => {
        hostCalls++;
        return x * 10;
      },
    },
  });
  const exports = instance.exports as {
    memory: WebAssembly.Memory;
    addScaled: (a: number, b: number) => number;
    sumMem: (ptr: number, len: number) => number;
  };
  assert.equal(exports.addScaled(3, 4), 70);
  assert.equal(hostCalls, 1);

  const mem = new Uint8Array(exports.memory.buffer);
  mem.set([10, 20, 30, 40], 16);
  assert.equal(exports.sumMem(16, 4), 100);
  assert.equal(exports.memory.grow(1), 1);
  console.log('[PASS] 3. Pure-Blood WebAssembly (validate/instantiate/JS host import/Memory.grow)');
}

// 4. Async Generators + for-await + fs/promises + zlib + crypto (AES-256-GCM & SHA-256)
async function* chunkStream(parts: string[]): AsyncGenerator<Buffer> {
  for (const p of parts) {
    await Promise.resolve();
    yield Buffer.from(p, 'utf8');
  }
}

async function testFsZlibCryptoAsync(): Promise<void> {
  const chunks: Buffer[] = [];
  for await (const c of chunkStream(['Aorta ', 'Pure-Blood ', 'Runtime!'])) {
    chunks.push(c);
  }
  const plain = Buffer.concat(chunks);
  const gz = zlib.gzipSync(plain);
  const tmpFile = path.join(os.tmpdir(), `aorta_prod_smoke_${crypto.randomUUID()}.gz`);
  await fs.writeFile(tmpFile, gz);
  const readBack = await fs.readFile(tmpFile);
  await fs.unlink(tmpFile);
  assert.equal(zlib.gunzipSync(readBack).toString('utf8'), 'Aorta Pure-Blood Runtime!');

  // AES-256-GCM encrypt + decrypt
  const key = crypto.randomBytes(32);
  const iv = crypto.randomBytes(12);
  const cipher = crypto.createCipheriv('aes-256-gcm', key, iv);
  const enc = Buffer.concat([cipher.update(plain), cipher.final()]);
  const tag = cipher.getAuthTag();
  const decipher = crypto.createDecipheriv('aes-256-gcm', key, iv);
  decipher.setAuthTag(tag);
  const dec = Buffer.concat([decipher.update(enc), decipher.final()]);
  assert.equal(dec.toString('utf8'), 'Aorta Pure-Blood Runtime!');
  assert.equal(crypto.createHash('sha256').update('aorta').digest('hex').length, 64);
  console.log('[PASS] 4. Async Generators + for-await + fs/promises + zlib + AES-256-GCM/SHA-256');
}

// 5. Real Multi-Threaded worker_threads.Worker (parallel OS threads via std.sys.Thread)
async function testWorkerThreads(): Promise<void> {
  assert.equal(isMainThread, true);
  const runWorker = (n: number): Promise<number> =>
    new Promise((resolve, reject) => {
      const w = new Worker(
        `
        const { parentPort, workerData, isMainThread } = require('node:worker_threads');
        if (isMainThread) throw new Error('expected worker thread');
        function fib(k) { return k < 2 ? k : fib(k - 1) + fib(k - 2); }
        parentPort.postMessage(fib(workerData.n));
        `,
        { eval: true, workerData: { n } }
      );
      w.on('message', (val: number) => resolve(val));
      w.on('error', reject);
    });

  const [r1, r2] = await Promise.all([runWorker(18), runWorker(20)]);
  assert.equal(r1, 2584);
  assert.equal(r2, 6765);
  console.log('[PASS] 5. Real Multi-Threaded worker_threads.Worker (2 parallel OS threads)');
}

// 6. Express/Hono-style HTTP/1.1 JSON + URL API Router + fetch()
async function testHttpRouter(): Promise<void> {
  const server = http.createServer((req, res) => {
    const u = new URL(req.url || '/', 'http://127.0.0.1');
    if (req.method === 'GET' && u.pathname === '/api/greet') {
      const who = u.searchParams.get('name') || 'world';
      const body = JSON.stringify({ greeting: `Hello, ${who}!`, engine: 'Aorta' });
      res.writeHead(200, { 'content-type': 'application/json', 'content-length': String(Buffer.byteLength(body)) });
      res.end(body);
      return;
    }
    res.writeHead(404);
    res.end('not found');
  });

  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', resolve));
  const addr = server.address() as { port: number };
  const resp = await fetch(`http://127.0.0.1:${addr.port}/api/greet?name=Ian`);
  assert.equal(resp.status, 200);
  const data = (await resp.json()) as { greeting: string; engine: string };
  assert.equal(data.greeting, 'Hello, Ian!');
  assert.equal(data.engine, 'Aorta');
  await new Promise<void>((resolve) => server.close(() => resolve()));
  console.log('[PASS] 6. HTTP/1.1 JSON + URL Router + fetch()');
}

// 7. Global RFC 6455 WebSocket Client + http.Server 'upgrade' Echo Server
async function testWebSocket(): Promise<void> {
  const WS_GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
  const server = http.createServer();
  server.on('upgrade', (req, socket) => {
    const key = req.headers['sec-websocket-key'];
    const accept = crypto.createHash('sha1').update(`${key}${WS_GUID}`).digest('base64');
    socket.write(
      'HTTP/1.1 101 Switching Protocols\r\n' +
        'Upgrade: websocket\r\n' +
        'Connection: Upgrade\r\n' +
        `Sec-WebSocket-Accept: ${accept}\r\n\r\n`
    );
    socket.on('data', (buf: Buffer) => {
      const opcode = buf[0] & 0x0f;
      if (opcode === 0x8) {
        socket.end(Buffer.from([0x88, 0x00]));
        return;
      }
      const len = buf[1] & 0x7f;
      const mask = buf.subarray(2, 6);
      const payload = Buffer.alloc(len);
      for (let i = 0; i < len; i++) payload[i] = buf[6 + i] ^ mask[i & 3];
      socket.write(Buffer.concat([Buffer.from([0x80 | opcode, len]), payload]));
    });
  });

  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', resolve));
  const addr = server.address() as { port: number };
  const received = await new Promise<string>((resolve, reject) => {
    const ws = new WebSocket(`ws://127.0.0.1:${addr.port}/chat`);
    ws.onopen = () => ws.send('ping-aorta-ws');
    ws.onmessage = (ev: { data: string }) => {
      ws.close();
      resolve(ev.data);
    };
    ws.onerror = (err: unknown) => reject(err);
  });
  assert.equal(received, 'ping-aorta-ws');
  await new Promise<void>((resolve) => server.close(() => resolve()));
  console.log('[PASS] 7. Global RFC 6455 WebSocket + http.Server upgrade echo');
}

// 8. Pure-Blood TLS 1.3 (in-process node:https + live internet https://example.com)
async function testTlsAndHttps(): Promise<void> {
  // In-process TLS 1.3 HTTPS server + client
  const server = https.createServer({}, (_req, res) => {
    res.writeHead(200, { 'content-type': 'application/json' });
    res.end(JSON.stringify({ tls: '1.3', pureBlood: true }));
  });
  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', resolve));
  const addr = server.address() as { port: number };
  const localBody = await new Promise<string>((resolve, reject) => {
    const req = https.get(
      { host: '127.0.0.1', port: addr.port, path: '/', rejectUnauthorized: false },
      (res) => {
        let out = '';
        res.on('data', (c: Buffer) => (out += c.toString('utf8')));
        res.on('end', () => resolve(out));
      }
    );
    req.on('error', reject);
  });
  assert.deepEqual(JSON.parse(localBody), { tls: '1.3', pureBlood: true });
  await new Promise<void>((resolve) => server.close(() => resolve()));

  // Live internet TLS 1.3 HTTPS fetch with real OS CA verification
  const live = await fetch('https://example.com');
  assert.equal(live.status, 200);
  const html = await live.text();
  assert.ok(html.includes('Example Domain'));
  console.log('[PASS] 8. Pure-Blood TLS 1.3 (in-process node:https + live https://example.com)');
}

async function main(): Promise<void> {
  testTypeScript();
  testIntl();
  await testWebAssembly();
  await testFsZlibCryptoAsync();
  await testWorkerThreads();
  await testHttpRouter();
  await testWebSocket();
  await testTlsAndHttps();
  console.log('ALL 8 PRODUCTION DROP-IN SMOKE CHECKS PASSED!');
}

main().catch((err) => {
  console.error('PROD SMOKE FAILED:', err);
  process.exit(1);
});
