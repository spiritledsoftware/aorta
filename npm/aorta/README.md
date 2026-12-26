# @spiritledsoftware/aorta

High-performance ECMAScript, TypeScript, and WebAssembly runtime written in Blood.

## Install

```sh
npm install -g @spiritledsoftware/aorta
```

Or run directly with `npx`:

```sh
npx @spiritledsoftware/aorta -e 'console.log(2 + 2)'
npx @spiritledsoftware/aorta --version
```

## Supported Platforms

Prebuilt binaries are installed automatically via platform-specific optional dependencies:

- macOS Apple Silicon (`darwin-arm64`)
- Linux x86_64 (`linux-x64`)
- Linux arm64 (`linux-arm64`)

Intel macOS (`darwin-x64`) and Windows are not currently prebuilt (Blood `v0.0.23` has no Intel macOS toolchain and the JIT memory layer targets POSIX).

To point the CLI shim at a custom binary, set `AORTA_BINARY_PATH=/path/to/aorta`.

## Alternative Installers

**Shell installer (macOS / Linux):**

```sh
curl -fsSL https://aorta.spiritledsoftware.com/install.sh | sh
```

**Homebrew:**

```sh
brew install spiritledsoftware/tap/aorta
```

## Documentation

- Getting Started: https://aorta.spiritledsoftware.com/docs/getting-started/
- Repository: https://github.com/spiritledsoftware/aorta
- License: MIT
