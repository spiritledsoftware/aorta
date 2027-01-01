---
title: CLI reference
description: Command-line flags, package manager options, file extensions, STDIN execution, NODE_OPTIONS, TLS options, and permission flags verified from src/main.blood.
---

```text
Usage: aorta [FLAGS...] [FILE...] [-- ARGS...]
```

Running `aorta` with no arguments on an interactive TTY prints the version banner and exits `0`. When STDIN is piped with no file or `-e`/`-p` snippet, Aorta executes STDIN directly.

## Supported file extensions

| Extension | Mode |
| :--- | :--- |
| `.js` | CommonJS or ESM (resolved from nearest `package.json` `"type"` and syntax) |
| `.mjs` | ES Module |
| `.cjs` | CommonJS |
| `.ts`, `.cts`, `.tsx` | Native TypeScript type-stripping (`src/ts_strip.blood`) |
| `.mts` | Native TypeScript ES Module |
| `.wasm` | Native WebAssembly ESM entrypoint |

Scripts starting with a `#!` shebang have the shebang line stripped automatically.

## Execution and evaluation flags

| Flag | Behavior |
| :--- | :--- |
| `-e`, `--eval CODE` | Evaluate inline JS code (auto-detects ESM syntax unless `--input-type=commonjs` is set) |
| `-p`, `--print CODE`, `-pe`, `-ep` | Evaluate inline JS code and print the result to stdout |
| `-c`, `--check` | Check syntax without executing the file |
| `--module` | Force ES Module execution for the next file or snippet |
| `--input-type=module`, `--input-type=commonjs` | Set module or CommonJS mode for `-e`, `-p`, or STDIN (disallowed on file entrypoints, matching Node.js) |
| `--entry-url` | Treat the entrypoint as a `file://` or `data:` URL |
| `-r`, `--require SPEC` | Preload a CommonJS module before running the entrypoint |
| `--import SPEC` | Preload an ES Module (including `file://` and `data:` URLs) with Top-Level `await` completion |
| `-C`, `--conditions COND` | Add a custom package `"exports"` resolution condition |
| `--experimental-package-map PATH` | Load a package map file for ESM resolution |
| `--env-file PATH` | Load environment variables from a `.env` file before execution |
| `--env-file-if-exists PATH` | Accepted as a value flag; not implemented (only `--env-file PATH` loads a `.env` file) |
| `-v`, `--version` | Print `aorta 0.5.0` and exit |
| `-h`, `--help` | Print CLI usage summary and exit |

## Engine, GC, and JIT flags

| Flag | Behavior |
| :--- | :--- |
| `--no-jit` | Disable the pure-Blood ARM64 and x86_64 JIT and OSR compiler (runs strictly in the bytecode VM) |
| `--expose-gc`, `--expose_gc` | Expose `globalThis.gc()` to trigger mark-sweep collection |
| `--allow-natives-syntax` | Enable V8 `%` intrinsic syntax (used by V8 `mjsunit` suites) |
| `--expose-externalize-string` | Expose string externalization helpers for test runners |
| `--build-snapshot [ENTRY]` | Build a startup snapshot blob (default `snapshot.blob`) |
| `--snapshot-blob PATH` | Boot the runtime from a snapshot blob |

## Diagnostics, warnings, and timeouts

| Flag | Behavior |
| :--- | :--- |
| `--no-warnings` | Suppress runtime warnings |
| `--disable-warning CODE` | Suppress a specific warning code or type |
| `--redirect-warnings PATH` | Write warnings to a file path |
| `--no-deprecation`, `--throw-deprecation`, `--pending-deprecation` | Control deprecation warning handling (`NODE_PENDING_DEPRECATION=1` also enables pending deprecations) |
| `--enable-source-maps` | Enable source map support |
| `--trace-promises` | Instrument promise creation and resolution |
| `--trace-sync-io` | Trace synchronous I/O calls |
| `--process-timeout DURATION` | Abort the process with exit code `124` after a duration with unit (`ms`, `s`, `m`, or `h`, such as `30s`) |
| `--report-on-process-timeout`, `--process-timeout-worker-stacks` | Modifiers valid only alongside `--process-timeout` |
| `--preserve-symlinks`, `--preserve-symlinks-main` | Preserve symlinks when resolving modules |
| `--no-experimental-require-module`, `--experimental-require-module` | Toggle synchronous `require(esm)` support |

## TLS, certificates, and permissions

| Flag | Behavior |
| :--- | :--- |
| `--use-system-ca`, `--no-use-system-ca` | Enable or disable OS root certificates (`std.sys.TlsRoots`) |
| `--use-bundled-ca`, `--no-use-bundled-ca` | Accepted; bundled root CAs are always loaded, so these flags have no effect |
| `--use-openssl-ca` | Accepted; only suppresses `NODE_DEBUG_NATIVE` crypto certificate-loading diagnostics |
| `--tls-min-v1.0`, `--tls-min-v1.1`, `--tls-min-v1.2`, `--tls-min-v1.3` | Set minimum TLS protocol version |
| `--tls-max-v1.2`, `--tls-max-v1.3` | Set maximum TLS protocol version (errors if lower than `--tls-min-*`) |
| `--tls-cipher-list`, `--tls-keylog`, `--tls-groups` | Configure TLS cipher list, keylog output, and key-exchange groups |
| `--secure-heap N`, `--secure-heap-min N` | Validate power-of-two secure heap sizes |
| `--permission`, `--experimental-permission` | Enable the Node.js permission model |
| `--allow-fs-read`, `--allow-fs-write`, `--allow-child-process`, `--allow-env` | `--allow-fs-read` and `--allow-child-process` are enforced in permission mode; `--allow-env` is only reported by `process.permission.has('env', ...)`; `--allow-fs-write` is accepted but has no effect |

## Package manager and forced Aorta runtime (`--aorta`)

When running package scripts or binaries via `aorta run`, `aorta exec`, `aorta dlx`, `aorta x`, workspace `-r run`, or `aorta install` lifecycle scripts, pass `--aorta` to force `node` and `#!/usr/bin/env node` (or `#!/usr/bin/node`) scripts, including nested `node` subprocesses, onto Aorta instead of Node.js or Bun:

```text
aorta --aorta run <script> [-- ARGS...]
aorta run --aorta <script> [-- ARGS...]
aorta --aorta exec <cmd> [ARGS...]
aorta exec --aorta <cmd> [ARGS...]
aorta --aorta dlx <pkg> [ARGS...]
aorta dlx --aorta <pkg> [ARGS...]
aorta x --aorta <pkg> [ARGS...]
```

- **Override.** Pass `--no-aorta` (globally or before the script or command name) to disable forced Aorta runtime even when enabled via environment variable or config.
- **Passthrough boundaries.** `--aorta` and `--no-aorta` after `--` or after the executed command or package name in `exec`, `dlx`, or `x` pass through unmodified to the target tool.
- **Environment variable.** Set `AORTA_FORCE_RUNTIME=1` to enable by default (`AORTA_FORCE_RUNTIME=0` disables).
- **Config toggle.** Run `aorta config set runtime aorta` (add `--location=project` for project `.npmrc`), and `aorta config set runtime default` (or `aorta config delete runtime`) to disable.
- **Precedence.** CLI flags (`--aorta`, `--no-aorta`) override `AORTA_FORCE_RUNTIME`, which overrides `runtime` config, which defaults to off.

## `NODE_OPTIONS`

Aorta parses `NODE_OPTIONS` before CLI arguments using shell-style quote splitting. Supported flags include `--require`/`-r`, `--import`, `--env-file`, `--conditions`/`-C`, `--input-type`, `--disable-warning`, `--no-warnings`, `--expose-gc`, `--permission`, `--allow-child-process`, `--allow-fs-read`, `--enable-source-maps`, and `--trace-promises`.

Consistent with Node.js, `--process-timeout`, `--report-on-process-timeout`, and `--process-timeout-worker-stacks` are rejected inside `NODE_OPTIONS` with exit code `9`.
