---
title: Node and Web APIs
description: Compatibility across 25 official Node.js test suites, pure-Blood TLS 1.3, WebSocket, fetch, worker_threads, WebAssembly, and ECMA-402 Intl.
---

Aorta implements a modular Node.js and Web API runtime in pure Blood (`src/node_*.blood`, `src/tls13.blood`, `src/wasm_*.blood`). Compatibility is verified against upstream `nodejs/node` `test/parallel` and `test/es-module` using the upstream `test/common/index.js` test helper.

## Official Node.js test suites (25 / 25 at 100.0%)

Total: **2,504 / 2,504** official tests passing, with zero failures, crashes, or timeouts.

| Suite | Passed / Total | Coverage |
| :--- | ---: | :--- |
| `http` | 422 / 422 | HTTP/1.1 keep-alive, chunked trailers, pipelining, timeouts |
| `fs` | 373 / 373 | Sync, callback, `fs/promises`, streams, watch, `SIGXFSZ`/`EFBIG` |
| `stream` | 278 / 278 | `Readable`, `Writable`, `Transform`, `Duplex`, `pipeline`, `stream/iter` |
| `tls` | 253 / 253 | Pure-Blood TLS 1.3, X.509 verification, SNI, cluster tickets |
| `esm` | 219 / 219 | ES Modules, CJS interop, `require(esm)`, `vm`, `defer`, `.ts`, `.wasm` |
| `crypto` | 171 / 171 | Hashes, HMAC, AES-GCM/CBC-CTS, RSA/ECDSA/Ed25519/KEM, X.509, WebCrypto |
| `net` | 170 / 170 | TCP, Unix domain sockets, Happy Eyeballs `autoSelectFamily` |
| `child-process` | 108 / 108 | `spawn`, `exec`, `execFile`, `fork`, IPC, stdio |
| `zlib` | 104 / 104 | gzip, deflate, raw, Brotli, Zstd, CRC32, CRC64NVME |
| `process` | 102 / 102 | `argv`, `env`, `nextTick`, `--process-timeout`, worker stacks |
| `buffer` | 70 / 70 | `Buffer` allocation, encodings, slicing, TypedArray interop |
| `timers` | 47 / 47 | `setTimeout`, `setInterval`, `setImmediate`, `timers/promises` |
| `stream2` | 27 / 27 | Stream2 flowing and paused state machines |
| `event-emitter` | 26 / 26 | `EventEmitter` ordering, `once`, max listeners, error handling |
| `dns` | 25 / 25 | UDP `dgram` and RFC 1035 resolver |
| `util` | 25 / 25 | `inspect`, `format`, `promisify`, `types`, `TextEncoder`/`TextDecoder` |
| `path` | 18 / 18 | POSIX and Windows path operations |
| `url` | 14 / 14 | WHATWG `URL`/`URLSearchParams` and legacy `node:url` |
| `webstreams` | 14 / 14 | `ReadableStream`, `WritableStream`, `TransformStream` |
| `assert` | 13 / 13 | `strict`, `deepStrictEqual`, `rejects`, `throws` |
| `os` | 7 / 7 | Platform, CPU, memory, and temporary directory helpers |
| `events` | 5 / 5 | `once`, `on`, `EventTarget`, `AbortSignal` |
| `querystring` | 5 / 5 | Query parsing and serialization |
| `string-decoder` | 4 / 4 | Multi-byte UTF-8 and UTF-16 streaming decode |
| `stream3` | 4 / 4 | Stream3 backpressure and piping |

Additional built-in modules include `http2`, `cluster`, `node:test`, `vm`, and `async_hooks`.

## Pure-Blood TLS 1.3 and HTTPS

Aorta does not link OpenSSL or BoringSSL. `src/tls13.blood` implements RFC 8446 TLS 1.3 client and server handshakes (`AES-128-GCM`, `AES-256-GCM`, `ChaCha20-Poly1305`, X25519) plus X.509 DER and PEM chain verification (`Ed25519`, `RSA-PSS`, `RSA-PKCS#1 v1.5`, `ECDSA P-256/P-384`) against OS system root certificates via `std.sys.TlsRoots`. That single implementation backs `node:tls`, `node:https`, global `fetch('https://...')`, and `wss://` WebSockets.

## Multi-threaded `worker_threads`

`node:worker_threads` spawns OS threads through `std.sys.Thread` with isolated VM instances, `workerData`, `parentPort.postMessage`, and `eval: true` support.

## Global Web APIs

- **`fetch` and HTTP/1.1.** Standard `fetch`, `Request`, `Response`, `Headers`, and `AbortSignal`.
- **Global `WebSocket`.** RFC 6455 client supporting `ws://` and `wss://`, alongside `http.Server` `'upgrade'` handlers.
- **`WebAssembly`.** Full `globalThis.WebAssembly` 1.0 MVP (plus `v128.const`, bulk memory, sign-extension, and saturating truncation) and JS-String Builtins with bidirectional JS host imports and `SharedArrayBuffer`-backed shared linear memories.
- **ECMA-402 `Intl`.** Lazy pure-Blood `Intl.NumberFormat`, `Intl.PluralRules`, `Intl.ListFormat`, `Intl.Segmenter`, and related locale formatters with no external ICU data bundle.
- **Web Streams and encoding.** `ReadableStream`, `WritableStream`, `TransformStream`, `TextEncoder`, `TextDecoder`, `URL`, `URLSearchParams`, and `WebCrypto`.
