---
title: Getting Started
description: Prerequisites, building Aorta from source, running JS/TS/Wasm files, and running the unit and compliance test suites.
---

Aorta builds directly from source into a single native binary (`target/aorta`). There are no prebuilt installers yet, so building locally is the supported path.

## Prerequisites

- [Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.23) `v0.0.23` on your `PATH`
- `clang` and `lld` (for linking and compiling `csrc/jit_mem.c`)
- macOS on Apple Silicon (`arm64`, required for native ARM64 JIT execution and benchmarks) or Linux (`x86_64`)

## Build from source

Clone the repository and compile a release binary with thin LTO:

```sh
git clone https://github.com/spiritledsoftware/aorta.git
cd aorta
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta
```

To type-check the Blood codebase without running a full release build:

```sh
BLOOD_CC=clang BLOOD_CPU=generic blood check
```

## Run JavaScript, TypeScript, and Wasm

Evaluate an inline expression:

```sh
./target/aorta -e 'console.log("hello from aorta", 6 * 7)'
```

Evaluate and print the result:

```sh
./target/aorta -p '2 ** 16'
```

Run a native TypeScript file with zero build step (this runs all 8 production smoke checks including `Intl`, `WebAssembly`, `fs`/`zlib`/`crypto`, `worker_threads`, `http`, `WebSocket`, and live TLS 1.3):

```sh
./target/aorta tools/prod_smoke.ts
```

Run a JavaScript or Node.js script:

```sh
./target/aorta bench/node/10_http_loopback.js
```

Run a `.wasm` file directly through the native Wasm ESM loader:

```sh
./target/aorta module.wasm
```

## Run unit and compliance tests

Run a single pure-Blood unit test file while iterating:

```sh
blood test src/parser_tests.blood
```

Run the full pure-Blood unit test suite (`272 / 272`):

```sh
blood test
```

Run upstream V8 `mjsunit` (`3 / 3` suites) or official Node.js test suites (`25 / 25` suites) against your built binary:

```sh
python3 tools/v8_runner.py --binary ./target/aorta --suite standard --jobs 6 --timeout 4
python3 tools/node_runner.py --binary ./target/aorta --suite http --jobs 6 --timeout 20
```

When reporting a bug on GitHub, include your commit SHA, OS and architecture, a minimal reproducer, and whether the issue still reproduces with `--no-jit`.
