---
title: Getting started
description: Install Aorta via curl, PowerShell, Homebrew, or npm, run JavaScript, TypeScript, and WebAssembly, or build from source.
---

Prebuilt 16 MB native binaries ship for macOS (Apple Silicon `arm64`), Linux (`x86_64`, `arm64`), and Windows (`x86_64`) with no external runtime dependencies.

## Install

### Shell script (macOS Apple Silicon and Linux)

```sh
curl -fsSL https://aorta.spiritledsoftware.com/install.sh | sh
```

The script fetches the latest GitHub Release, checks the archive's SHA-256 checksum against the release manifest, and installs the binary to `~/.local/bin/aorta`.

Override the release version or install prefix with `AORTA_VERSION` and `AORTA_PREFIX` (or `--version` and `--prefix`):

```sh
curl -fsSL https://aorta.spiritledsoftware.com/install.sh | AORTA_VERSION=v0.5.0 AORTA_PREFIX="$HOME/.local" sh
```

Prebuilt macOS binaries require Apple Silicon (`arm64`). Linux binaries ship for both `x86_64` and `arm64`.

### PowerShell (Windows x86_64)

```powershell
irm https://aorta.spiritledsoftware.com/install.ps1 | iex
```

The PowerShell script fetches the latest GitHub Release, verifies the `.zip` archive's SHA-256 checksum against the release manifest, and installs `aorta.exe` to `%LOCALAPPDATA%\Programs\aorta\aorta.exe`.

Override the release version or target directory with `AORTA_VERSION` and `AORTA_INSTALL_DIR` (or `AORTA_PREFIX` to install under `<prefix>\bin\aorta.exe`):

```powershell
$env:AORTA_VERSION = "v0.5.0"
$env:AORTA_INSTALL_DIR = "$env:LOCALAPPDATA\Programs\aorta"
irm https://aorta.spiritledsoftware.com/install.ps1 | iex
```

Prebuilt Windows binaries target `x86_64` (`x86_64-pc-windows-msvc`).

### Homebrew

```sh
brew install spiritledsoftware/tap/aorta
```

### npm and npx

Install globally:

```sh
npm install -g @spiritledsoftware/aorta
```

Or run once without a global install:

```sh
npx @spiritledsoftware/aorta -e "console.log(2 + 2)"
```

## Verify your install

Check the installed version:

```sh
aorta --version
```

Evaluate an inline expression:

```sh
aorta -e 'console.log("hello from aorta", 6 * 7)'
```

Evaluate and print the result:

```sh
aorta -p '2 ** 16'
```

Run a TypeScript file directly with no build step:

```sh
aorta smoke.ts
```

Run a `.wasm` file through the native Wasm ESM loader:

```sh
aorta module.wasm
```

Install project dependencies or run a `package.json` script with the built-in package manager:

```sh
aorta install --frozen-lockfile
aorta --aorta run build
```

## Build from source

Building locally requires:

- [Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.28) `v0.0.28` on your `PATH`
- `clang` and `lld` (for linking and compiling `csrc/jit_mem.c` and `csrc/proc_exit.c`)
- macOS on Apple Silicon (`arm64`) or Linux (`x86_64` or `arm64`)

Clone the repository and compile a release binary with thin LTO:

```sh
git clone https://github.com/spiritledsoftware/aorta.git
cd aorta
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta
```

Type-check the Blood codebase without running a release build:

```sh
BLOOD_CC=clang BLOOD_CPU=generic blood check
```

Run the 8-part smoke suite (`Intl`, `WebAssembly`, `fs`/`zlib`/`crypto`, `worker_threads`, `http`, `WebSocket`, and live TLS 1.3) or a benchmark script against your local binary:

```sh
./target/aorta tools/prod_smoke.ts
./target/aorta bench/node/10_http_loopback.js
```

### Run unit and compliance tests

Run one pure-Blood unit test file while iterating:

```sh
blood test src/parser_tests.blood
```

Run the full pure-Blood unit test suite (`769` tests):

```sh
blood test
```

Run upstream V8 `mjsunit` (`3 / 3` suites) or official Node.js test suites (`25 / 25` suites) against your built binary:

```sh
python3 tools/v8_runner.py --binary ./target/aorta --suite standard --jobs 6 --timeout 4
python3 tools/node_runner.py --binary ./target/aorta --suite http --jobs 6 --timeout 20
```

When reporting a bug on GitHub, include your version or commit SHA, OS and architecture, a minimal reproducer, and whether it still reproduces with `--no-jit`.
