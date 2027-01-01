# Aorta Pure-Blood JavaScript/Node.js Package Manager — Architecture & Module Contracts

**Status:** Live architecture and module-contract reference for Aorta `0.5.0` (Blood `v0.0.28`); Section 7 preserves the dated historical Wave 6B (`cdf63d2`) benchmark record.\
**Implementation:** 10 Core PM Modules + 10 Unit Test Suites in `namespace aorta`, plus TLS 1.3 hardening & E2E/Bench harnesses  
**Blood Compiler Baseline:** `0.0.28` (`package.blood` & `csrc/`; zero PM-specific C/FFI)\
**Verified Inputs:**
- Historical Wave 2/6 design inputs (`aorta-pm-stdlib-audit.md`, `aorta-pm-baseline-bench.md`) are not tracked in this repository.
- Current-tree inspection of `src/pm_*.blood`, `src/main.blood`, `src/tls13.blood`, `tools/test_pm_e2e.py`, and `tools/bench_pm.py`.

---

## 1. Non-Negotiable Engineering Constraints

Every Wave 2 worker **MUST** obey all constraints below. Violations fail review immediately.

### 1.1 Pure-Blood & Process Boundaries
1. **Zero new C/FFI:** `package.blood` and `csrc/jit_mem.c` MUST NOT be modified. Zero new `extern` symbols, zero C helpers.
2. **Zero shelling out for package-manager operations:** NEVER spawn `curl`, `wget`, `tar`, `gzip`, `gunzip`, `cp`, `ln`, `rm`, `mkdir`, `chmod`, `shasum`, `pnpm`, `npm`, `bun`, `aube`, or any external helper. Every network, TLS, HTTP, gzip, tar, SHA-512/256/1, JSON, YAML, symlink, hardlink, CoW clonefile, and `fchmod` operation MUST use Blood stdlib or pure-Blood Aorta modules.
3. **Sole permitted child-process API:** `std.sys.run_raw_inherit(cmd: std.sys.RawCommand, opts: std.sys.SpawnOptions) -> std.sys.Exit` is used **ONLY** for:
   - User scripts (`run`, `test`, `start`, `stop`, `restart`, script shorthand),
   - `exec` / `dlx` (`x`) binary invocations, and
   - Explicitly opted-in package lifecycle scripts (`preinstall`, `install`, `postinstall`).
4. **Pre-VM dispatch in `src/main.blood`:** PM invocations MUST intercept inside `cli_main()` immediately after `let args = std.os.args()` and **before** `let vm = Vm.new()`. No `Vm`, `Heap`, `Shape`, or JS/Node builtins are ever allocated on PM code paths.

### 1.2 Blood v0.0.28 Language & Stdlib Rules (Mandatory for All 10 Modules)
- **Comments:** `//` and `///` ONLY. Block comments `/* ... */` are a syntax error.
- **Mutability:** NO `let mut` — all `let` bindings are mutable by default. Use `mut` ONLY on function parameters (`mut x: T`) and call sites (`foo(mut x)`).
- **Numeric casts:** NO `as` casts. Use `.to_u64()`, `.to_i64()`, `.to_i32()`, `.to_u32()`, `.to_u16()`, `.to_u8()`, `.to_f64()`.
- **Overflow:** Annotate hashing, binary codec, checksum, and bitwise functions with `@overflow(wrap)`.
- **Option/Result:** ALWAYS use dot-prefixed variants `.Some(x)`, `.None`, `.Ok(x)`, `.Err(e)` and pattern checks `if x is .Some(v)` / `let .Some(v) = x else { ... }`.
- **Collections:** NO `Vec.first()`, `Vec.last()`, `Vec.iter()`, or `Map.iter()`. Use `v[i]`, `v.view_of()`, `v.get_view(i)`, `for x in v`, `for i in 0..v.len()`, `m.for_each { k, v => ... }`.
- **Derives:** NO `Clone` in `@derive(...)` (`.clone()` is structural). Use `@derive(Copy, std.Eq)` or `@derive(std.Eq, std.Show)` as appropriate.
- **Visibility & namespace:** ALL 10 PM modules live in `namespace aorta`. Use `priv fn` for helpers (with per-module prefixes to prevent any accidental collision) and `pub fn` ONLY for contracted symbols.
- **OS threads (`std.sys.Thread.spawn`):** Worker entry functions MUST capture **zero locals**, take `move arg: A` (`std.Portable`), return `T: std.Portable`, and declare ONLY `shareable` services in `needs { ... }`:
  - **Shareable (ALLOWED in threads):** `std.sys.Fs`, `std.sys.Clock`, `std.sys.Process`, `std.sys.Net`, `std.sys.Dns`, `std.sys.Poll`, `std.sys.Stdio`, `std.sys.Random`, `std.sys.TlsRoots`, `std.sys.Threads`.
  - **Non-shareable (FORBIDDEN in threads):** `std.sys.Host` (contains non-shareable services), `std.sys.Env`, `std.sys.Unix`, `std.sys.Signals`, `std.sys.Tty`. Read all env vars on the main thread and pass strings explicitly in worker structs.
- **Verified stdlib idioms (current tree):**
  - Current directory: `std.sys.Fs.resolve(".")` (NOT `std.sys.cwd()`).
  - Stat: `std.sys.Fs.stat(p)` / `Fs.lstat(p)` is `lstat` (does not follow symlinks); use `Fs.stat_follow_os(OsPath.from_str(p))` to follow symlinks. Mtime nanoseconds: `st.modified.ns: i64`.
  - Atomic write (fast, no `fsync`): `std.sys.Fs.write_atomic(path, bytes)`.
  - CoW clonefile / fast copy: `std.sys.Fs.copy_file_with(from, to, CopyOptions { overwrite: .Replace, mode: .Preserve })` (auto-uses APFS `fclonefileat` on macOS and `copy_file_range` on Linux).
  - Hard link: `std.sys.Fs.link_os(std.path.OsPath.from_str(from), std.path.OsPath.from_str(to))`.
  - Symlink: `std.sys.Fs.symlink(target, link)`.
  - `chmod`: open fd (`Fs.open(path, .Read)` or `Fs.open_mode_os(OsPath.from_str(path), .CreateNew, mode)`) then `std.sys.set_file_mode(fd, mode)`.
  - File locking: `std.sys.Fs.with_lock(lock_path, .Exclusive, || { ... })`.
  - JSON: `std.json.{Doc, Cursor, Value, Writer}` (NEVER `src/json_engine.blood`).
  - Crypto & Base64: `std.crypto.{Sha512, sha512, sha256, sha1}` + `std.enc.base64_str(digest, .Standard)` / `base64_decode_vec`.
  - Fast hashing: `std.hash.wyhash(bytes, seed)`.
  - Gzip: `std.compress.gzip.Decoder` (streaming `push_bounded` / `finish_bounded`) and `decompress_into` with `max_out = 268_435_456u64` (256 MiB cap).
  - RFC 3339 timestamps: `std.time.parse_rfc3339(s)` + `std.sys.Clock.wall().ns`.
  - Reusable pure-Blood HTTP helpers in `src/node_net_http.blood`: `nnc_parse_http_url`, `nnc_find_crlfcrlf`, `nnc_decode_chunked_ext`, `nnc_resolve_redirect_url`, `nnc_bytes_eq_ci`, `nnc_bytes_parse_u64`.

---

## 2. Performance Architecture & Exact Benchmark Targets

### 2.1 Exact Targets to Beat (Apple M1, macOS APFS, Sequential Median)

Derived directly from `aorta-pm-baseline-bench.md` against `pnpm 12.30.1`, `bun 1.5.0`, `aube 2.13.0`, and `aubr`:

| Workload | Current Leader (Baseline) | Aorta Target Wall | Aorta Target CPU | Aorta Target Peak RSS |
| --- | --- | --- | --- | --- |
| Warm install — Small (5 pkgs) | `bun` (13.57 ms / 11.01 ms / 9.20 MiB) | **< 6 ms** (beat 13.5 ms) | **< 6 ms** | **< 6 MiB** (beat 9.2 MiB) |
| Warm install — Medium (86 pkgs) | `bun` (30.75 ms / 41.95 ms / 9.20 MiB) | **< 8 ms** (beat 30.7 ms) | **< 10 ms** | **< 8 MiB** (beat 9.2 MiB) |
| Warm install — Large (270 pkgs) | `aube_gvs` (75.43 ms / 105.93 ms), `bun` (9.20 MiB) | **< 10 ms** (beat 75.4 ms) | **< 15 ms** | **< 9 MiB** (beat 9.2 MiB) |
| No-op install (5 / 86 / 270 pkgs) | `aube_local` (10.35–11.63 ms), `bun` (8.27 ms / 9.12 MiB) | **< 4 ms** (beat 10.3 ms) | **< 3 ms** | **<= 4 MiB** (beat 9.1 MiB) |
| Script run (`true`) | `pnpm` (17.10 ms), `bun` (15.94 ms), `aubr` (2.31 MiB) | **< 10 ms** (beat 17.1 ms) | **< 8 ms** | **<= 3–4 MiB** |
| Script run (`node -e "..."`) | `pnpm` (49.85 ms), `bun` (48.07 ms) | **< 44 ms** (beat 49.8 ms) | **< 42 ms** | ~50 MiB (Node floor) |
| Monorepo warm (2 workspace pkgs) | `bun` (18.16 ms / 15.81 ms / 9.14 MiB) | **< 9 ms** (beat 18.2 ms) | **< 9 ms** | **< 8 MiB** (beat 9.1 MiB) |
| Monorepo `-r run` (2 workspace pkgs) | `pnpm` (102.35 ms / 86.47 ms), `aube_gvs` (49.16 MiB) | **< 95 ms** (beat 102.4 ms) | **< 80 ms** | **< 49 MiB** |
| Cold install — Small (5 pkgs) | `bun` (218.32 ms / 34.02 ms / 14.46 MiB) | **< 180 ms** (beat 218 ms) | **< 30 ms** | **< 12 MiB** (beat 14.5 MiB) |
| Cold install — Medium (86 pkgs) | `bun` (607.34 ms / 386.82 ms / 27.33 MiB) | **< 500 ms** (beat 607 ms) | **< 300 ms** | **< 22 MiB** (beat 27.3 MiB) |

### 2.2 Five Architectural Pillars That Achieve These Targets

#### Pillar 1: Pre-Linked Immutable Global Virtual Store (GVS) + Single Binary `index.bin`
Why `aube_gvs` (75 ms) still takes >10 ms on Large (270 pkgs): it creates 270 local symlinks inside `node_modules/.aube/` AND `stat()`s every global store directory. Aorta eliminates both:

1. **Content-Addressable Store (CAS):** `~/.aorta/store/v1/`
   - `files/<h0..2>/<sha512-hex>`: immutable raw unpacked files (deduplicated across every package version on the machine).
   - `index/<h0..2>/<sri-hex>.apkg`: JSON package manifest (`pkg_key`, `integrity`, optional `source_dir`, `has_install_script`, `bins`, `files[{rel_path, mode, size, sha512_hex}]`); the binary aggregate cache is `<store_dir>/cas_index.bin` (`AOCAS001`).
2. **Pre-Linked Global Virtual Store (GVS):** `~/.aorta/gvs/v1/<sanitized-name>@<version>-<gvs_hash16>/`
   - Contains `node_modules/<pkg_name>/` (CoW-cloned or hardlinked from CAS blobs) **plus sibling symlinks** inside `node_modules/<dep_name> -> ../../../<dep-gvs-dir>/node_modules/<dep_name>` for every resolved transitive dependency of that node!
   - `gvs_key` is computed bottom-up (deterministic topological post-order; cycles broken canonically by sorted strongly-connected component key):
     - Non-cyclic node: `gvs_hash64 = wyhash(pkg_key || "\0" || integrity || "\0" || sorted[(alias_name, hex16(dep_gvs_hash64)) with "=" between pair and "\0" terminator], PM_RES_GVS_SEED)`.
     - Cyclic SCC: canonical `SCC:` buffer over sorted members' `snapshot_key`, `pkg_key`, `integrity`, and `INT:`/`EXT:` edge tags, then per-node `wyhash(snapshot_key || "\0" || scc_hex, PM_RES_GVS_SEED)`.
     - `gvs_hash16 = lower_hex_16(gvs_hash64)`
   - Because `gvs_hash16` cryptographically commits to the package's exact tarball SRI **and** its complete transitive dependency closure (including peer sets & overrides), every GVS directory is **100% immutable and globally shareable across all projects**.
3. **Single Binary GVS Index:** `~/.aorta/gvs/index.bin`
   - Fixed 32-byte header (`magic = "AOGVS001"`, `version = 1u32`, `entry_count: u32`, `total_bins: u32`, `pool_len: u32`, `checksum: u64`) followed by sorted 36-byte `GvsIndexEntry` records (`gvs_hash64`, `sri_hash64`, `dir_name_off`, `dir_name_len`, `bin_first`, `bin_count`, `flags`), a `total_bins × 16-byte` bin-record array (`name_off`, `name_len`, `rel_off`, `rel_len`), and a UTF-8 string pool; checksum is `wyhash(entries + bin_records + pool, PM_ST_GVS_SEED)` (`src/pm_store.blood:1993-2097`).
   - Loaded in **one** `Fs.read` syscall (~50 µs for 10,000 cached packages), binary-searched in memory. Zero per-package `stat()` syscalls during warm installs!
4. **O(direct_deps) Project Materialization (`--node-linker gvs`, default):**
   - For each importer (root or workspace member), Aorta creates ONLY:
     - `node_modules/<direct_dep> -> <gvs_dir>/node_modules/<direct_dep>` (for external deps)
     - `node_modules/<ws_dep> -> <relative_path_to_workspace_pkg>` (for `workspace:*` deps)
     - `node_modules/.bin/<bin_name>` shims for direct deps' `bin` entries
     - `node_modules/.modules.yaml` (YAML text matching `pnpm` `layoutVersion: 5`)
     - `node_modules/.aorta-state` (binary state header)
   - On Large (270 total pkgs, 10 direct deps): **10 symlinks + ~4 bin shims + 2 metadata files = <25 syscalls total -> <10 ms wall time!**
   - Fallback linkers: `--node-linker isolated` (local `node_modules/.pnpm/` virtual store with APFS CoW `copy_file_with`) and `--node-linker hoisted` (flat `node_modules/` via CoW `copy_file_with`) + `--shamefully-hoist` (hoists transitive deps into root `node_modules/` alongside GVS/isolated).

#### Pillar 2: Binary Lockfile Acceleration Sidecar (`~/.aorta/cache/lock/<hash16>.ablock`)
Parsing a 300-package YAML lockfile takes 5–15 ms even in native code. Aorta caches the parsed, validated `Lockfile` + precomputed `gvs_hash64` keys in a flat binary sidecar:
- Cache path: `~/.aorta/cache/lock/<wyhash_hex16(canonical_project_root)>.ablock`.
- Header (64 bytes, `AOBLK002`, version `2`):
  - `[0..8]` magic `"AOBLK002"`, `[8..12]` version `u32 = 2`, `[12]` format tag `u8`, `[13]` settings flags `u8` (bit 0 `auto_install_peers`, bit 1 `exclude_links_from_lockfile`), `[14..16]` reserved `u16`
  - `[16..20]` `fp_count`, `[20..24]` `importer_count`, `[24..28]` `package_count`, `[28..32]` `snapshot_count`
  - `[32..36]` `str_count`, `[36..40]` `str_table_bytes`, `[40..44]` `catalog_count`, `[44..48]` `override_count`
  - `[48..56]` `graph_hash: u64`, `[56..64]` `checksum: u64` (`wyhash(payload, wyhash(header[0..56], PM_LF_SEED_PAYLOAD))`)
- Payload: string table (`str_count × ([u32 len][utf8 bytes])`), then body (`lv_str_idx` + fingerprints + catalogs + overrides + importers + packages + snapshots).
- Fingerprint body records are 40 bytes each (`path` string index `u32`, `path_hash: u64`, `size: u64`, `mtime_sec: u64`, `mtime_nsec: u32`, `fast_hash: u64`) for `package.json`, lockfile (`pnpm-lock.yaml` / `aube-lock.yaml` / `bun.lock` / `package-lock.json`), `pnpm-workspace.yaml`, and each workspace member `package.json`.
- Validation on warm install: `Fs.stat` each fingerprinted path (~3 µs/file). If `(size, mtime_sec, mtime_nsec)` match for all inputs, decode the flat string pool + fixed records directly in **<0.3 ms** (zero YAML parsing!); small files (`size <= 262_144`) with a non-zero `fast_hash` are also re-read and `wyhash`-verified (`src/pm_lockfile.blood:4880-4887`). If any file changed (or `--no-cache` is set), re-parse YAML/JSON and atomically refresh `.ablock` via `Fs.write_atomic`.

#### Pillar 3: Binary `node_modules/.aorta-state` Header (<4 ms No-Op Install)
- Written atomically to `<project_root>/node_modules/.aorta-state` at the end of every install:
  - Fixed 64-byte header (`magic = "AORTAST1"` `[0..8]`, `version = 1u32` `[8..12]`, `linker_mode: u8` `[12]`, `shamefully_hoist` `[13]`, `prod_only` `[14]`, `dev_only` `[15]`, `no_optional` `[16]`, three zero bytes `[17..20]`, `input_count: u32` `[20..24]`, `graph_hash: u64` `[24..32]`, `gvs_index_mtime_ns: i64` `[32..40]`, `cfg_hash: u64` `[40..48]`, `direct_dep_count: u32` `[48..52]`, `importer_count: u32` `[52..56]`, `header_wyhash: u64` `[56..64]`).
  - Followed by `input_count` × 36-byte records (`path_off: u32`, `path_len: u32`, `size: u64`, `mtime_sec: u64`, `mtime_nsec: u32`, `fast_hash: u64`) + path string bytes. Missing inputs use `size = u64.MAX`; small files (`<= 32_768`) store `fast_hash` and are re-hashed by `pm_state_is_fresh` (`src/pm_store.blood:4187-4460`).
- On `aorta install` (without `--force`):
  1. `Fs.read("node_modules/.aorta-state")` (1 syscall).
  2. Verify `magic`, `version`, `linker_mode`, install option flags (`--prod`/`--dev`/`--no-optional`/`--shamefully-hoist`) and `cfg_hash`.
  3. `Fs.stat` each recorded input (`package.json`, lockfile, `pnpm-workspace.yaml`, workspace manifests) + verify `Fs.exists` on `node_modules/.modules.yaml` (and if `gvs`, verify `~/.aorta/gvs/index.bin` exists).
  4. If all match -> print nothing (or concise status if TTY) and exit `0` in **<4 ms** and **<=4 MiB RSS**!
- `aorta run` parses `package.json` via `std.json.Doc` (including dependency-section presence and `pre`/`post` hooks) and auto-syncs when `node_modules/.aorta-state` is missing or stale unless `--no-sync` is passed; lockfile detection/stat occurs only on that auto-sync path. Fast-path execution on macOS/Linux uses `ProcSys.execve` with the runtime shim, falling back to `run_raw_inherit` for shell fallback/pre-post scripts.

#### Pillar 4: Zero-Temp-File Streaming Cold Pipeline
Cold install latency is dominated by TLS handshakes, packument JSON parsing, and tarball download + decompress + extract + hash + disk writes. Aorta pipelines all of them across OS threads with **zero `.tgz` temp files**:

```
Main Thread: resolve workspace & manifests -> load cached OS CA roots once (roots_der, denied_der)
    │
    ▼ (std.sys.Thread.spawn, worker pool: default concurrency 8 -> up to 28 TLS workers, 5 non-TLS macOS / 8 else; explicit concurrency capped at 32, shareable needs ONLY)
Worker Thread (persistent keep-alive TLS 1.3 connection to registry host):
    ├─ Phase A (Metadata): GET /<pkg> with Accept: application/vnd.npm.install-v1+json
    │    + If-None-Match: <etag> (uses ~/.aorta/cache/meta/<hash16>.meta cache)
    │    + Falls back to full packument ONLY when --min-release-age > 0 (needs `time` map)
    │    + Streams headers via nnc_find_crlfcrlf, parses via std.json.Doc, drops Doc immediately
    │
    └─ Phase B (Tarball Pipeline — ZERO temp .tgz on disk):
         TLS 1.3 recv (32 KiB) ──► TlsClient.feed_rx ──► HTTP body slice (Content-Length / chunked)
                                                              │
                                    ┌─────────────────────────┴──────────────────────────┐
                                    ▼                                                    ▼
                      std.crypto.Sha512.update()                     std.compress.gzip.Decoder.push_bounded()
                      (in-flight SRI verification)                   (32 KiB read/inflate chunks, 256 MiB cap)
                                                                                         │
                                                                                         ▼
                                                                     TarStreamParser.feed() (512B USTAR/PAX/GNU)
                                                                     • validates path & symlink safety
                                                                     • computes per-file SHA-512
                                                                     • streams each entry directly to disk in the
                                                                       per-process stage dir
                                                                       (`<store_dir>/pkgs/.stage-<pid>-<nonce>/`)
                                                                                         │
                                    ┌────────────────────────────────────────────────────┘
                                    ▼
                      On EOF: verify Sha512.finish() == lockfile SRI BEFORE committing!
                      • Mismatch -> abort deletes stage dir, fail with PmErrorKind.IntegrityMismatch
                      • Match -> commit/rename extracted dir (`source_dir`) + merge `cas_index.bin`
```

#### Pillar 5: Startup & Peak RSS Discipline
- **Zero VM init:** Pre-VM hook in `src/main.blood` ensures `Vm`, `Heap`, `Shape`, `AtomTable`, and JS builtins are never touched.
- **No retained raw JSON/YAML buffers:** Packument `std.json.Doc` and raw HTTP response buffers are dropped per-package immediately after extracting compact `PackumentSummary` structs.
- **Bounded worker count & buffers:** Default concurrency `8` scales the resolver pool to up to 28 TLS workers (5 non-TLS on macOS / 8 otherwise; explicit concurrency capped at 32), 32 KiB read/inflate chunks -> keeps peak RSS **<9 MiB** on warm/no-op installs and **<22 MiB** on 86-pkg cold installs.
- **Fast `run` path:** Single `package.json` read + `std.json.Doc` scan for `"scripts"` and dependency-section presence, auto-sync check when `.aorta-state` is missing/stale (unless `--no-sync`), and `ProcSys.execve` with runtime shim (falling back to `run_raw_inherit`) -> targets **<=2–4 MiB** parent RSS and **<10 ms** wall on `true`.

---

## 3. Literal Drop-In `pnpm` Parity

### 3.1 `argv[0]` & Subcommand Dispatch Precedence

`src/main.blood` extracts `argv[0]` via `std.os.argv0_bytes()`, strips directory path to basename (handling `/` and `\`), and calls `pm_try_dispatch_exec(argv0_raw, args.view_of()) -> Option<u8>` (the production pre-VM entry point; `pm_try_dispatch` is the test-only entry that never invokes `execve`):

| `argv[0]` Basename | Dispatch Behavior |
| --- | --- |
| `pnpm`, `aube` | **Full pnpm mode.** All commands, flags (`-r`, `-F`, `-C`, `-w`), and script shorthand active. Empty args prints pnpm-compatible help and returns `.Some(0)`. |
| `pnpx`, `aubx` | **Direct `dlx` mode.** Rewrites args as `["dlx", ...args]` and returns `.Some(rc)`. |
| `aubr` | **Direct `run` mode.** Rewrites args as `["run", ...args]` and returns `.Some(rc)`. |
| `aorta` (or any other name) | **Hybrid mode (zero regression to Aorta JS/Node CLI):** |

**Exact dispatch rules in `aorta` mode (evaluated in strict order):**
1. If `args.len() == 0` -> return `.None` (fall through to existing Aorta REPL/banner).
2. If `args[0] == "pm"` -> strip `"pm"`, dispatch remaining args in PM mode, return `.Some(rc)`.
3. If `args[0]` starts with `"-"` -> check if it is a PM-only workspace prefix flag (`-r`, `--recursive`, `-F`, `--filter`, `--filter-prod`, `-C`, `--dir`, `-w`, `--workspace-root`) followed by a PM command; if so, dispatch PM mode. Otherwise (e.g., `-e`, `-p`, `-v`, `--version`, `--help`, `--allow-natives-syntax`, `--no-jit`, etc.) -> return `.None` immediately (zero filesystem calls!).
4. If `args[0]` is a built-in PM command (`install`, `i`, `add`, `remove`, `rm`, `uninstall`, `un`, `uni`, `update`, `up`, `ci`, `clean-install`, `run`, `exec`, `dlx`, `x`, `list`, `ls`, `why`, `outdated`, `prune`, `store`, `config`, `init`, `pack`, `verify`, `migrate`, `lockfile`, `test`, `start`, `stop`, `restart`):
   - **File-safety guard:** If `args[0]` contains a path separator (`/` or `\`) OR ends with `.js`/`.mjs`/`.cjs`/`.ts`/`.mts`/`.cts`/`.wasm` -> return `.None` (JS runtime). Otherwise dispatch PM mode!
5. **Script shorthand fallback:** If `args[0]` is NOT a flag, NOT a built-in PM command, does NOT contain `/` or `\`, does NOT exist on disk (`!std.sys.Fs.exists(args[0])`), AND `./package.json` exists and contains `scripts[args[0]]` -> dispatch as `run <args[0]> <args[1..]>` and return `.Some(rc)`.
6. Otherwise -> return `.None` (fall through to Aorta JS/TS/WASM runtime).

### 3.2 Complete CLI Command & Flag Matrix

#### Subcommands
| Command | Aliases | Behavior |
| --- | --- | --- |
| `install` | `i`, `ci`, `clean-install` | Install dependencies (`ci` implies `--frozen-lockfile` + clean `node_modules`). Honors no-op `.aorta-state`, `.ablock` sidecar, GVS default. |
| `add <spec...>` | `a` | Resolve & add packages to `package.json` (`dependencies` by default; `-D` dev, `-O` optional, `--save-peer` peer, `-E` exact), update lockfile & `node_modules`. |
| `remove <pkg...>` | `rm`, `uninstall`, `un`, `uni` | Remove packages from `package.json`, prune unreachable lockfile entries & `node_modules` links. |
| `update [pkg...]` | `up` | Re-resolve within semver ranges (`--latest`/`-L` ignores ranges), refresh lockfile & `node_modules`. |
| `run <script> [-- args...]` | `run-script` | Run `package.json#scripts[script]` with `pre<script>`/`post<script>` hooks, `node_modules/.bin` prepended to `PATH`, `npm_lifecycle_event`, `npm_package_name`, `npm_package_version`, `INIT_CWD`. Lists scripts if `<script>` omitted. `--if-present` exits 0 if missing. |
| `test` / `start` / `stop` / `restart` | `t` (in pnpm mode) | Shorthand for `run test`, `run start`, `run stop`, `run restart`. |
| `exec <cmd> [args...]` | — | Execute `<cmd>` with `node_modules/.bin` (walking up to workspace root) prepended to `PATH` via `run_raw_inherit`. |
| `dlx <pkg[@ver]> [args...]` | `x` | Ephemerally resolve & install `<pkg>` into `~/.aorta/dlx/<hash>/` (reusing CAS/GVS, TTL 24h), execute its `bin` via `run_raw_inherit`. Supports `--package=<pkg>` / `-p`. |
| `list [pkg...]` | `ls` | Print dependency tree (`--depth=N`, default `0`; `--json`, `-P`/`--prod`, `-D`/`--dev`, `-r`). |
| `why <pkg>` | — | Print all dependency paths from importer(s) to `<pkg>` (`--json`, `-r`). |
| `outdated [pkg...]` | — | Query registry in parallel and display `Current / Wanted / Latest` table (`--json`, `-r`). |
| `prune` | — | Remove extraneous packages from `node_modules` (`--prod` removes `devDependencies`). |
| `store path\|prune\|status` | — | `path`: print CAS store dir; `status`: verify & report CAS/GVS stats; `prune`: GC unreferenced CAS/GVS entries. |
| `config get\|set\|list\|delete` | — | Read/write user `~/.npmrc` or project `.npmrc` (`--location=project\|user`, `--json`). |
| `init` | — | Scaffold minimal `package.json` (`-y`/`--yes`). |
| `pack` | — | Create deterministic `<name>-<ver>.tgz` honoring `files`, `.npmignore`/`.gitignore`, `package.json`, `README*`, `LICENSE*` using `pm_tar_create_gzip` (`--pack-destination`). |
| `verify` | — | Re-verify every installed package in `node_modules`, GVS, and CAS against lockfile SRI SHA-512 digests & symlink boundaries. Exits `0` if clean, `1` on tamper/drift. |
| `migrate` | — | Convert pnpm/aube/bun/npm lockfile to plain-text `# aorta-lock v1` `aorta.lock` (options `--from`, `-o/--output`, `--force`, `--dry-run`, `--remove-old`, `--json`). |
| `lockfile inspect [path]` | — | Inspect/verify text `aorta.lock` or `.ablock` (`--json`, `-C`). |
| `pm cache dir\|ls\|clean` | — | Manage `~/.aorta/cache` (metadata cache, `.ablock` sidecars, node shims). |

#### Global & Command Flags
| Flag | Alias / Env | Semantics |
| --- | --- | --- |
| `--dir <path>` | `-C <path>` | Change project directory before resolving workspace/manifests. |
| `--recursive` | `-r` | Run command across all workspace packages in topological order. |
| `--filter <selector>` | `-F <selector>` | Filter workspace packages (repeatable). Supports `<pkg>`, `<glob>`, `<pkg>...` (pkg + deps), `...<pkg>` (pkg + dependents), `...<pkg>...`, `<pkg>^...` / `...^<pkg>` (exclude self), `./dir` / `{./dir}`, `!<selector>` (negation). |
| `--workspace-root` | `-w` | Target workspace root package explicitly (required for `add`/`remove` in workspace root unless `--ignore-workspace-root-check`). |
| `--frozen-lockfile` / `--no-frozen-lockfile` | `CI=true` (auto-enables) | Fail if lockfile is missing or out of sync with `package.json` / `pnpm-workspace.yaml`. |
| `--lockfile-only` | — | Update lockfile without materializing `node_modules`. |
| `--prefer-frozen-lockfile` | — | Skip resolution when lockfile satisfies manifests (default: `true`). |
| `--node-linker <mode>` | `npm_config_node_linker` | `gvs` (default, immutable global virtual store), `isolated` (local `node_modules/.pnpm/`), `hoisted` (flat `node_modules/`). |
| `--shamefully-hoist` | `shamefully-hoist=true` | Hoist all transitive packages to root `node_modules/` alongside virtual store. |
| `--package-import-method <m>` | — | `auto` (default: CoW clonefile -> hardlink -> copy), `clone`, `hardlink`, `copy`. |
| `--prod` / `--dev` / `--no-optional` | `-P`, `-D` (on `install`/`ls`) | Filter dependency groups during install/prune/list. |
| `--save-dev` / `--save-optional` / `--save-peer` / `--save-exact` | `-D`, `-O`, `-E` (on `add`) | Target dependency section & exact pinning on `add`. |
| `--offline` / `--prefer-offline` | — | Never hit network (`--offline`) or prefer cached metadata/CAS (`--prefer-offline`). |
| `--min-release-age <dur>` | `--minimum-release-age` | Reject package versions published more recently than `<dur>` (seconds integer or `1h`/`24h`/`7d` suffix). |
| `--allow-scripts` / `--allow-build=<pkg>` / `--ignore-scripts` / `--no-ignore-scripts` / `--deny-build=<pkg>` | — | Control lifecycle script execution (default-deny; see Section 5). |
| `--store-dir <path>` / `--cache-dir <path>` / `--registry <url>` | `AORTA_STORE_DIR`, `AORTA_CACHE_DIR`, `AORTA_REGISTRY`, `NPM_CONFIG_REGISTRY` | Override store, cache, or default registry URL. |
| `--force` | `-f` | Bypass `.aorta-state` no-op check and re-materialize `node_modules`. |
| `--silent` / `-q` / `--quiet` / `--json` / `--parallel` / `--no-sort` / `--stream` / `--workspace-concurrency <n>` / `--reporter <v>` | `-s` | Output & workspace execution controls. Note `-s` works both globally and after `run`. |
| `--if-present` / `--no-sync` | — | `run`: exit 0 if script missing / skip auto-sync. |
| `--ignore-workspace-root-check` | `-W` | Allow `add`/`remove` on workspace root. |
| `--no-cache` | — | Disable metadata/lockfile caches. |
| `--config.<key>=<value>` | — | Override any config key inline. |
| `--aorta` / `--no-aorta` | `AORTA_FORCE_RUNTIME`, `npm_config_runtime`, `runtime` config | Force/disable `node` scripts on Aorta. |
| `-p` / `--package <pkg>` | — | `dlx`: package to run. |
| `--location project\|user` / `-g` / `--global` | — | `config` location control (`--global` sets `user`). |
| `--lockfile-format pnpm\|aube\|npm\|bun\|aorta` | — | Select lockfile format for read/write/migrate. |
| `--from` / `-o` / `--output` / `--dry-run` / `--remove-old` | — | `migrate` source/output/verification controls. |
| `--pack-destination <dir>` / `-y` / `--yes` | — | `pack` output directory / `init` defaults. |
| Environment | `AORTA_GVS_DIR`, `AORTA_DLX_DIR` | Override GVS/dlx directories (with `AORTA_STORE_DIR`, `AORTA_CACHE_DIR`, `AORTA_REGISTRY`, `AORTA_FORCE_RUNTIME`). |

### 3.3 Configuration & Workspace Resolution Order (Highest -> Lowest Priority)
1. **CLI flags** (`--registry`, `--node-linker`, `--min-release-age`, `--frozen-lockfile`, `--allow-scripts`, `--store-dir`, etc.)
2. **Environment variables** (`AORTA_*`, `NPM_CONFIG_*`, `npm_config_*`, `CI`)
3. **Workspace config** (`pnpm-workspace.yaml`, or `aube-workspace.yaml` fallback walking up to workspace root):
   - `packages: [...]`
   - `catalog: { pkg: range }` (stored as `"default"` catalog)
   - `catalogs: { name: { pkg: range } }`
   - `overrides: { selector: range }`
   - `onlyBuiltDependencies: [...]` / `ignoredBuiltDependencies: [...]` / `neverBuiltDependencies: [...]`
   - `allowBuilds: { pkg: bool }` (mapped into allow/deny lists)
   - `enableGlobalVirtualStore: bool` AND `virtualStoreType: 'global' | 'local'` (accepts both `pnpm 12` and `pnpm 13` keys!)
   - `nodeLinker`, `shamefullyHoist`, `autoInstallPeers`, `minimumReleaseAge`, `minimumReleaseAgeExcludes`, `hoistPattern`, `publicHoistPattern`, `peerDependencyRules`
4. **Root `package.json`** (`#pnpm.{overrides, onlyBuiltDependencies, ignoredBuiltDependencies, neverBuiltDependencies, allowBuilds, hoistPattern, publicHoistPattern, peerDependencyRules}`, top-level `#overrides`, `#trustedDependencies` Bun compat, `#workspaces` array or `{ packages, catalog, catalogs }`)
5. **Project `.npmrc`** (directory + workspace root)
6. **`/etc/npmrc`, user `~/.npmrc` & `~/.config/aorta/config.ini`** (lowest file priority: `/etc/npmrc`)
7. **Built-in defaults:**
   - `registry = "https://registry.npmjs.org"`
   - `node_linker = NodeLinker.Gvs`
   - `import_method = ImportMethod.Auto`
   - `auto_install_peers = true`
   - `ignore_scripts = false` (default-deny is enforced by the empty allow list; allowed packages execute via `onlyBuiltDependencies`/`trustedDependencies`/`--allow-build`, or `--allow-scripts`/`--ignore-scripts` overrides)
   - `store_dir = "$HOME/.aorta/store/v1"`
   - `gvs_dir = "$HOME/.aorta/gvs/v1"`
   - `cache_dir = "$HOME/.aorta/cache"`

### 3.4 Multi-Lockfile Interoperability & Exact `pnpm-lock.yaml` v9.0 Schema

**Detection precedence** (in workspace/project root unless `--lockfile-format` specified; `src/pm_lockfile.blood:611-646`):
1. `aorta.lock` (plain-text `# aorta-lock v1` git-diff-friendly lockfile; read & write; legacy binary `AOBLK` is rejected)
2. `pnpm-lock.yaml` (read v9.0 and v6.0; write byte-exact v9.0)
3. `aube-lock.yaml` (identical v9.0 schema; read & write v9.0)
4. `bun.lock` (JSONC `lockfileVersion: 2`, `configVersion: 1`; read with comment/trailing-comma stripper + `std.json`, write JSONC)
5. `package-lock.json` (npm v2/v3; read & write v3 via `std.json`)
6. If no lockfile exists -> default to writing `pnpm-lock.yaml` v9.0.

**Byte-exact `pnpm-lock.yaml` v9.0 serialization rules** (verified against `pnpm 12.30.1` and `aube 2.13.0`):
- Top-level section order: `lockfileVersion` -> `settings` -> `catalogs` (only if non-empty; unnamed `catalog:` under `default:`) -> `overrides` (only if non-empty) -> `importers` (`.` first, then sorted lexically) -> `packages` (sorted lexically) -> `snapshots` (sorted lexically).
- Blank line after each top-level section header and between entries inside `importers`, `packages`, and `snapshots`.
- Single-quoted `lockfileVersion: '9.0'`, single-quoted scoped keys (`'@sindresorhus/is@7.2.0'`), single-quoted `'catalog:'` (trailing colon), single-quoted version ranges starting with special YAML chars (`'>=18'`, `'*'`).
- Flow-style inline objects for `resolution: {integrity: sha512-...}` (and `tarball:` if non-standard), `engines: {node: '>=18'}`, `os: [...]`, `cpu: [...]`, `peerDependenciesMeta: ...`.
- `hasBin: true` emitted when package defines `bin`.
- Workspace links serialize as `specifier: workspace:*` / `version: link:../core` (relative POSIX path from importer directory to target workspace directory).
- `onlyBuiltDependencies` is NOT written into `pnpm-lock.yaml` v9.0 (kept in `pnpm-workspace.yaml` / `package.json#pnpm`).

---

## 4. Exact Blood Module Layout & Interface Contracts

All 10 modules declare `namespace aorta` (flat shared namespace across `src/*.blood`). Each symbol has **one unique owning file**; the blocks below document the contracted core, while the source files listed in each heading remain authoritative for additional current public helpers.

### 4.1 Acyclic Module Dependency DAG & Worker Assignment

```
Group 1 (Leaf — 0 external PM deps)    Group 2 (Config/Sec/Lock)       Group 3 (Net/Solver)           Group 4 (Store/CLI)
┌──────────────────────────────┐       ┌───────────────────────┐       ┌──────────────────────┐       ┌──────────────────────┐
│ src/pm_semver.blood          │◄──────│ src/pm_config.blood   │◄──────│ src/pm_registry.blood│◄──────│ src/pm_store.blood   │
│   (PmError, Semver*)         │       │ src/pm_security.blood │       │   (+ tls13.blood     │       │ src/pm_cli.blood     │
│ src/pm_yaml.blood            │◄──────│ src/pm_lockfile.blood │◄──────│    needs narrowing)  │◄──────│   (+ main.blood hook)│
│ src/pm_tar.blood             │       └───────────────────────┘       │ src/pm_resolver.blood│       └──────────────────────┘
└──────────────────────────────┘                                       └──────────────────────┘
```

**Private helper prefix convention (zero accidental collisions):**
`pm_sv_*` (`pm_semver`), `pm_ym_*` (`pm_yaml`), `pm_tar_*` (`pm_tar`), `pm_cfg_*` (`pm_config`), `pm_sec_*` (`pm_security`), `pm_lf_*` (`pm_lockfile`), `pm_reg_*` (`pm_registry`), `pm_res_*` (`pm_resolver`), `pm_st_*` (`pm_store`), `pm_cli_*` (`pm_cli`).

---

### 4.2 Group 1: `src/pm_semver.blood`, `src/pm_yaml.blood`, `src/pm_tar.blood`

#### Module 1: `src/pm_semver.blood`
Owns shared `PmError` (kept 100% `std.Portable` for `Thread.spawn`) and complete npm Semver parsing/matching.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum PmErrorKind {
    InvalidArg,
    Io,
    Parse,
    Semver,
    Network,
    Tls,
    Registry,
    Resolution,
    FrozenLockfile,
    IntegrityMismatch,
    SecurityBlocked,
    ReleaseAgeBlocked,
    ScriptFailed,
    NotFound,
}

pub struct PmError {
    pub kind: PmErrorKind,
    pub code: str,
    pub message: str,
    pub exit_code: u8,
}

pub fn PmError.new(kind: PmErrorKind, code: str, message: str) -> PmError
pub fn PmError.with_exit(kind: PmErrorKind, code: str, message: str, exit_code: u8) -> PmError
pub fn PmError.format(e: PmError) -> str

pub struct SemverVersion {
    pub major: u64,
    pub minor: u64,
    pub patch: u64,
    pub prerelease: Vec<str>,
    pub build: Vec<str>,
}

@derive(Copy, std.Eq, std.Show)
pub enum SemverOp {
    Eq,
    Lt,
    Le,
    Gt,
    Ge,
    Any,
}

pub struct SemverComparator {
    pub op: SemverOp,
    pub version: SemverVersion,
}

pub struct SemverComparatorSet {
    pub comparators: Vec<SemverComparator>,
}

pub struct SemverRange {
    pub raw: str,
    pub sets: Vec<SemverComparatorSet>, // OR-joined comparator sets
}

pub fn pm_semver_parse(raw: str) -> Result<SemverVersion, PmError>
pub fn pm_semver_format(v: SemverVersion) -> str
pub fn pm_semver_cmp(a: SemverVersion, b: SemverVersion) -> i32 // -1, 0, 1
pub fn pm_semver_parse_range(raw: str) -> Result<SemverRange, PmError>
pub fn pm_semver_satisfies(v: SemverVersion, r: SemverRange) -> bool
pub fn pm_semver_max_satisfying(versions: [SemverVersion], r: SemverRange) -> Option<u64> // index into versions
pub fn pm_semver_is_exact(raw: str) -> bool
pub fn pm_semver_is_dist_tag(raw: str) -> bool
pub fn pm_semver_parse_npm_alias(spec: str) -> Option<(str, str)> // "npm:foo@^1.0" -> ("foo", "^1.0")
pub fn pm_semver_expand_workspace_spec(spec: str, target_ver: str) -> str // "workspace:^" -> "^1.2.3"
```

#### Module 2: `src/pm_yaml.blood`
Owns pure-Blood YAML 1.2 subset parser & byte-exact pnpm v9.0 serializer.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum YamlKind {
    Null,
    Bool,
    Str,
    Seq,
    Map,
}

pub struct YamlEntry {
    pub key: str,
    pub val: YamlValue,
}

pub struct YamlValue {
    pub kind: YamlKind,
    pub bool_val: bool,
    pub str_val: str,
    pub seq_val: Vec<YamlValue>,
    pub map_val: Vec<YamlEntry>, // preserves insertion/sorted order deterministically
}

pub fn YamlValue.null_val() -> YamlValue
pub fn YamlValue.from_bool(b: bool) -> YamlValue
pub fn YamlValue.from_str(s: str) -> YamlValue
pub fn YamlValue.from_seq(items: Vec<YamlValue>) -> YamlValue
pub fn YamlValue.from_map(entries: Vec<YamlEntry>) -> YamlValue

pub fn pm_yaml_parse_all(src: str) -> Result<Vec<YamlValue>, PmError>
pub fn pm_yaml_parse(src: str) -> Result<YamlValue, PmError>
pub fn pm_yaml_get(v: YamlValue, key: str) -> Option<YamlValue>
pub fn pm_yaml_as_str(v: YamlValue) -> Option<str>
pub fn pm_yaml_as_bool(v: YamlValue) -> Option<bool>
pub fn pm_yaml_quote_scalar(s: str) -> str
pub fn pm_yaml_quote_key(k: str) -> str
pub fn pm_yaml_format_flow_map(entries: [(str, str)]) -> str
pub fn pm_yaml_stringify(v: YamlValue) -> str
```

#### Module 3: `src/pm_tar.blood`
Owns streaming USTAR/PAX/GNU-LongName tar parser with built-in security validation and `pack` tarball builder.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum TarEntryKind {
    File,
    Dir,
    Symlink,
    Hardlink,
    Other,
}

pub struct TarEntry {
    pub path: str,          // normalized relative path (leading "package/" stripped when requested)
    pub kind: TarEntryKind,
    pub mode: u32,          // masked to 0o777 (SUID/SGID/sticky stripped)
    pub size: u64,
    pub link_target: str,   // validated relative target for Symlink/Hardlink
    pub data: Vec<u8>,      // populated for File entries
}

pub struct TarExtractLimits {
    pub max_uncompressed_bytes: u64, // default 268_435_456 (256 MiB)
    pub max_files: u64,              // default 50_000
    pub strip_components: u32,       // default 1 (strips npm "package/" prefix)
}

pub fn TarExtractLimits.default() -> TarExtractLimits

pub struct TarStreamParser {
    pub limits: TarExtractLimits,
    pub header_buf: std.bytes.Bytes,
    pub cur_data: std.bytes.Bytes,
    pub cur_remaining: u64,
    pub cur_pad: u64,
    pub total_bytes: u64,
    pub file_count: u64,
    pub pax_path: Option<str>,
    pub pax_linkpath: Option<str>,
    pub pax_size: Option<u64>,
    pub gnu_long_name: Option<str>,
    pub gnu_long_link: Option<str>,
    pub cur_entry_meta: Option<TarEntry>,
    pub eof_zero_blocks: u8,
    pub finished: bool,
}

pub struct TarPackFile {
    pub rel_path: str, // e.g. "package/index.js"
    pub mode: u32,
    pub data: Vec<u8>,
}

pub fn pm_tar_parser_new(limits: TarExtractLimits) -> TarStreamParser
// Feeds decompressed tar bytes; appends completed validated TarEntry items to `out_entries`.
pub fn pm_tar_parser_feed(mut p: TarStreamParser, chunk: [u8], mut out_entries: Vec<TarEntry>) -> Result<(), PmError>
pub fn pm_tar_parser_finish(mut p: TarStreamParser, mut out_entries: Vec<TarEntry>) -> Result<(), PmError>
// One-shot streaming gzip inflate + tar parse (no temp files).
pub fn pm_tar_extract_gzip_bytes(tgz: [u8], limits: TarExtractLimits) -> Result<Vec<TarEntry>, PmError>
// Validates path has no "..", no leading "/", no NUL, no drive prefix; strips `strip_components`.
pub fn pm_tar_validate_relpath(raw: str, strip_components: u32) -> Result<Option<str>, PmError>
// Validates symlink/hardlink target cannot escape package root (self-contained in Group 1).
pub fn pm_tar_validate_link_target(entry_relpath: str, link_target: str) -> Result<(), PmError>
// Creates a valid USTAR .tar.gz archive in pure Blood (for `aorta pack`).
pub fn pm_tar_create_gzip(files: [TarPackFile]) -> Result<Vec<u8>, PmError>
```

---

### 4.3 Group 2: `src/pm_config.blood`, `src/pm_security.blood`, `src/pm_lockfile.blood`

#### Module 4: `src/pm_config.blood`
Owns `PmConfig`, `WorkspaceConfig`, `Manifest`, `.npmrc` parsing, workspace discovery, and `package.json` read/write via `std.json`.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum NodeLinker {
    Gvs,
    Isolated,
    Hoisted,
}

@derive(Copy, std.Eq, std.Show)
pub enum ImportMethod {
    Auto,
    Clone,
    Hardlink,
    Copy,
}

@derive(Copy, std.Eq, std.Show)
pub enum LockfileFormat {
    PnpmV9,
    AubeV9,
    PnpmV6,
    NpmV3,
    BunV2,
    AortaBin,
}

@derive(Copy, std.Eq, std.Show)
pub enum DepKind {
    Prod,
    Dev,
    Optional,
    Peer,
    PeerOptional,
}

@derive(Copy, std.Eq, std.Show)
pub enum PmRuntimeMode {
    Default,
    Aorta,
}

pub struct DepSpec {
    pub name: str,
    pub specifier: str,
    pub kind: DepKind,
}

pub struct BinEntry {
    pub name: str,
    pub rel_path: str,
}

pub struct PeerDependencyRules {
    pub ignore_missing: Vec<str> = [],
    pub allowed_versions: Vec<(str, str)> = [],
    pub allow_any: Vec<str> = [],
}

pub struct Manifest {
    pub dir: str,             // absolute directory path
    pub rel_dir: str,         // "." or "packages/app"
    pub name: str,
    pub version: str,
    pub is_private: bool,
    pub deps: Vec<DepSpec>,
    pub scripts: Vec<(str, str)>,
    pub bins: Vec<BinEntry>,
    pub engines_node: Option<str>,
    pub os_list: Vec<str>,
    pub cpu_list: Vec<str>,
    pub trusted_deps: Vec<str>,             // package.json#trustedDependencies
    pub pnpm_only_built: Vec<str>,          // package.json#pnpm.onlyBuiltDependencies
    pub pnpm_never_built: Vec<str>,         // package.json#pnpm.neverBuiltDependencies
    pub pnpm_overrides: Vec<(str, str)>,    // package.json#pnpm.overrides
    pub workspaces_globs: Vec<str>,         // package.json#workspaces
    pub workspaces_catalog: Vec<(str, str)>,
    pub workspaces_catalogs: Vec<(str, Vec<(str, str)>)>,
    pub raw_json: str,
    pub pnpm_hoist_pattern: Option<Vec<str>> = .None,
    pub pnpm_public_hoist_pattern: Option<Vec<str>> = .None,
    pub pnpm_peer_dep_rules: PeerDependencyRules = PeerDependencyRules { ignore_missing: [], allowed_versions: [], allow_any: [] },
}

pub struct WorkspaceConfig {
    pub root_dir: str,
    pub config_path: Option<str>, // path to pnpm-workspace.yaml or aube-workspace.yaml if found
    pub package_globs: Vec<str>,
    pub catalog: Vec<(str, str)>,                       // default catalog
    pub catalogs: Vec<(str, Vec<(str, str)>)>,          // named catalogs
    pub overrides: Vec<(str, str)>,
    pub only_built_deps: Vec<str>,
    pub ignored_built_deps: Vec<str>,
    pub enable_gvs: Option<bool>,                       // enableGlobalVirtualStore / virtualStoreType
    pub node_linker: Option<NodeLinker>,
    pub shamefully_hoist: Option<bool>,
    pub auto_install_peers: Option<bool>,
    pub min_release_age_sec: Option<u64>,
    pub min_release_age_excludes: Vec<str>,
    pub hoist_pattern: Option<Vec<str>> = .None,
    pub public_hoist_pattern: Option<Vec<str>> = .None,
    pub peer_dep_rules: PeerDependencyRules = PeerDependencyRules { ignore_missing: [], allowed_versions: [], allow_any: [] },
}

pub struct RegistryAuth {
    pub host_prefix: str, // e.g. "//registry.npmjs.org/"
    pub bearer_token: str,
    pub basic_auth: str,
}

pub struct PmConfig {
    pub project_dir: str,
    pub workspace_root: str,
    pub is_workspace: bool,
    pub registry: str,
    pub scoped_registries: Vec<(str, str)>, // ("@scope", "https://...")
    pub auth_entries: Vec<RegistryAuth>,
    pub store_dir: str,                     // ~/.aorta/store/v1
    pub gvs_dir: str,                       // ~/.aorta/gvs/v1
    pub cache_dir: str,                     // ~/.aorta/cache
    pub dlx_dir: str,                       // ~/.aorta/dlx
    pub node_linker: NodeLinker,
    pub import_method: ImportMethod,
    pub shamefully_hoist: bool,
    pub auto_install_peers: bool,
    pub frozen_lockfile: bool,
    pub frozen_lockfile_explicit: bool,
    pub prefer_frozen_lockfile: bool,
    pub lockfile_only: bool,
    pub offline: bool,
    pub prefer_offline: bool,
    pub ignore_scripts: bool,
    pub allow_all_scripts: bool,
    pub allow_build_pkgs: Vec<str>,
    pub deny_build_pkgs: Vec<str>,
    pub min_release_age_sec: u64,
    pub min_release_age_excludes: Vec<str>,
    pub concurrency: u64,                   // default 8
    pub silent: bool,
    pub is_ci: bool,
    pub lockfile_format: Option<LockfileFormat>,
    pub workspace: WorkspaceConfig,
    pub no_cache: bool = false,
    pub runtime: PmRuntimeMode = PmRuntimeMode.Default,
    pub runtime_explicit_disable: bool = false,
    pub hoist_pattern: Vec<str> = ["*"],
    pub public_hoist_pattern: Vec<str> = [],
    pub peer_dep_rules: PeerDependencyRules = PeerDependencyRules { ignore_missing: [], allowed_versions: [], allow_any: [] },
}

pub fn pm_cfg_parse_u64(s: str) -> Option<u64>
pub fn pm_cfg_parse_duration_sec(s: str) -> Option<u64>
pub fn pm_cfg_parse_linker(s: str) -> Option<NodeLinker>
pub fn pm_cfg_parse_import_method(s: str) -> Option<ImportMethod>
pub fn pm_cfg_parse_runtime(s: str) -> Option<PmRuntimeMode>
pub fn pm_cfg_parse_force_runtime_env(s: str) -> Option<bool>
pub fn pm_cfg_runtime_str(r: PmRuntimeMode) -> str
pub fn pm_resolve_force_runtime(
    cli_flag: Option<bool>,
    env_raw: Option<str>,
    cfg_runtime: PmRuntimeMode,
) -> bool

pub fn pm_config_load(start_dir: str) -> Result<PmConfig, PmError> needs { std.sys.Fs, std.sys.Env }
pub fn pm_config_parse_npmrc(src: str, env_vars: [(str, str)]) -> Vec<(str, str)>
pub fn pm_config_registry_for_pkg(cfg: PmConfig, pkg_name: str) -> str
pub fn pm_config_auth_for_url(cfg: PmConfig, url: str) -> Option<str> // returns Authorization header value
pub fn pm_config_get(cfg: PmConfig, key: str) -> Option<str>
pub fn pm_config_set(path: str, key: str, value: str) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_config_list(cfg: PmConfig) -> Vec<(str, str)>

pub fn pm_workspace_load(path: str, root_dir: str) -> Result<WorkspaceConfig, PmError> needs { std.sys.Fs }
pub fn pm_workspace_discover_manifests(cfg: PmConfig) -> Result<Vec<Manifest>, PmError> needs { std.sys.Fs }
pub fn pm_workspace_resolve_catalog(ws: WorkspaceConfig, catalog_spec: str, pkg_name: str) -> Result<str, PmError>

pub fn pm_manifest_read(dir: str, workspace_root: str) -> Result<Manifest, PmError> needs { std.sys.Fs }
pub fn pm_manifest_parse(raw: str, dir: str, rel_dir: str) -> Result<Manifest, PmError>
// Fast single-pass script lookup for `aorta run` (does NOT parse dependencies).
pub fn pm_manifest_read_script_fast(dir: str, script_name: str) -> Result<Option<(str, str, str)>, PmError> needs { std.sys.Fs } // (script_cmd, pkg_name, pkg_version)
pub fn pm_manifest_add_dep(dir: str, name: str, specifier: str, kind: DepKind) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_manifest_remove_dep(dir: str, name: str) -> Result<bool, PmError> needs { std.sys.Fs }
```

#### Module 5: `src/pm_security.blood`
Owns SRI verification, default-deny lifecycle script policy, release-age gating, path/symlink guards, and `aorta verify`.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum SriAlg {
    Sha512,
    Sha384,
    Sha256,
    Sha1,
}

pub struct SriDigest {
    pub alg: SriAlg,
    pub bytes: Vec<u8>,
    pub raw: str,
}

pub struct ScriptPolicy {
    pub ignore_all: bool,
    pub allow_all: bool,
    pub allowed_pkgs: Vec<str>, // merged onlyBuiltDependencies + trustedDependencies + --allow-build
    pub denied_pkgs: Vec<str>,  // merged ignoredBuiltDependencies + neverBuiltDependencies + --deny-build
}

@derive(Copy, std.Eq, std.Show)
pub enum VerifyStatus {
    Ok,
    Missing,
    IntegrityMismatch,
    SymlinkEscape,
    UnexpectedFile,
}

pub struct VerifyItem {
    pub pkg_key: str,
    pub status: VerifyStatus,
    pub detail: str,
}

pub struct VerifyReport {
    pub checked_packages: u64,
    pub checked_files: u64,
    pub ok: bool,
    pub items: Vec<VerifyItem>,
}

pub fn pm_sri_parse(sri: str) -> Result<SriDigest, PmError>
pub fn pm_sri_format_sha512(digest: [u8; 64]) -> str
pub fn pm_sri_verify_bytes(data: [u8], expected_sri: str) -> Result<(), PmError>
pub fn pm_sri_verify_sha512_digest(actual: [u8; 64], expected_sri: str) -> Result<(), PmError>

pub fn pm_script_policy_build(cfg: PmConfig, root_manifest: Manifest) -> ScriptPolicy
pub fn pm_script_is_allowed(policy: ScriptPolicy, pkg_name: str) -> bool

// Checks RFC 3339 `published_iso` against `now_unix_sec` and `min_age_sec`.
pub fn pm_check_release_age(
    pkg_name: str,
    version: str,
    published_iso: str,
    now_unix_sec: i64,
    min_age_sec: u64,
    excludes: [str],
) -> Result<(), PmError>

pub fn pm_validate_package_name(name: str) -> Result<(), PmError>
pub fn pm_validate_symlink_within(root_dir: str, link_rel: str, target: str) -> Result<(), PmError>
pub fn pm_sec_glob_match(pat: str, text: str) -> bool
pub fn pm_script_is_explicitly_denied(policy: ScriptPolicy, pkg_name: str) -> bool
pub fn pm_sec_symlink_within_any(roots: [str], link_abs: str, target: str) -> bool
pub fn pm_sec_verify_pkg_dir_symlinks(pkg_root: str, cur_dir: str, rel_prefix: str, depth: u64, mut checked_files: u64) -> Option<str> needs { std.sys.Fs }
pub fn pm_verify_project(cfg: PmConfig, lock: Lockfile) -> Result<VerifyReport, PmError> needs { std.sys.Fs }
pub fn pm_verify_project_base(cfg: PmConfig, lock: Lockfile, bin_cas: Map<str, CasPackageIndex>) -> Result<VerifyReport, PmError> needs { std.sys.Fs }
```

#### Module 6: `src/pm_lockfile.blood`
Owns the unified `Lockfile` IR, multi-format readers/writers (`pnpm-lock.yaml` v9.0 & v6.0, `aube-lock.yaml`, `package-lock.json` v2/v3, `bun.lock` v2 JSONC, plain-text `# aorta-lock v1` `aorta.lock`; legacy binary `AOBLK` is rejected), and the binary `.ablock` acceleration sidecar.

```blood
namespace aorta

pub struct LockDepEntry {
    pub name: str,
    pub specifier: str,
    pub version: str, // e.g. "7.8.6", "link:../core", "1.0.0(react@19.0.0)"
    pub kind: DepKind,
}

pub struct LockImporter {
    pub rel_dir: str, // "." or "packages/app"
    pub deps: Vec<LockDepEntry>,
}

pub struct LockPackage {
    pub key: str,              // e.g. "@sindresorhus/is@7.2.0" or "commander@13.1.0"
    pub name: str,
    pub version: str,
    pub integrity: str,        // "sha512-..."
    pub tarball_url: str,      // empty means standard registry URL
    pub engines_node: str,
    pub os_list: Vec<str>,
    pub cpu_list: Vec<str>,
    pub has_bin: bool,
    pub deprecated: str,
    pub peer_deps: Vec<(str, str)>,
    pub peer_deps_optional: Vec<str>,
    pub optional: bool,
    pub libc_list: Vec<str> = [],
    pub requires_build: bool = false,
}

pub struct LockSnapshot {
    pub key: str, // e.g. "is-odd@3.0.1" or "pkg@1.0.0(peer@2.0.0)"
    pub pkg_key: str,
    pub dependencies: Vec<(str, str)>,          // (dep_name, target_snapshot_key_or_version)
    pub optional_dependencies: Vec<(str, str)>,
    pub transitive_peer_deps: Vec<str>,
    pub gvs_hash64: u64,                        // precomputed & cached in .ablock
}

pub struct LockfileSettings {
    pub auto_install_peers: bool,
    pub exclude_links_from_lockfile: bool,
}

pub struct Lockfile {
    pub format: LockfileFormat,
    pub lockfile_version: str, // "9.0"
    pub settings: LockfileSettings,
    pub catalogs: Vec<(str, Vec<(str, str, str)>)>, // (catalog_name, [(pkg, specifier, version)])
    pub overrides: Vec<(str, str)>,
    pub importers: Vec<LockImporter>,
    pub packages: Vec<LockPackage>,
    pub snapshots: Vec<LockSnapshot>,
}

pub struct AblockFingerprint {
    pub path: str,
    pub path_hash: u64,
    pub size: u64,
    pub mtime_sec: i64,
    pub mtime_nsec: u32,
    pub fast_hash: u64,
}

pub fn pm_lockfile_detect(workspace_root: str) -> Option<(str, LockfileFormat)> needs { std.sys.Fs }
pub fn pm_lockfile_read(path: str, fmt: LockfileFormat) -> Result<Lockfile, PmError> needs { std.sys.Fs }
pub fn pm_lockfile_parse_pnpm_v9(src: str) -> Result<Lockfile, PmError>
pub fn pm_lockfile_parse_pnpm_v6(src: str) -> Result<Lockfile, PmError>
pub fn pm_lockfile_parse_npm(src: str) -> Result<Lockfile, PmError>
pub fn pm_lockfile_parse_bun(src: str) -> Result<Lockfile, PmError>

pub fn pm_lockfile_write(path: str, lock: Lockfile) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_lockfile_serialize_pnpm_v9(lock: Lockfile) -> str
pub fn pm_lockfile_serialize_npm_v3(lock: Lockfile, root_name: str, root_version: str) -> str
pub fn pm_lockfile_serialize_bun_v2(lock: Lockfile, manifests: [Manifest]) -> str

pub fn pm_lockfile_make_pkg_key(name: str, version: str) -> str
pub fn pm_lockfile_parse_pkg_key(key: str) -> Result<(str, str), PmError>
pub fn pm_lockfile_format_name(fmt: LockfileFormat) -> str
pub fn pm_lockfile_matches_manifests(lock: Lockfile, manifests: [Manifest], ws: WorkspaceConfig) -> bool

// Plain-text `# aorta-lock v1` codec (current `aorta.lock`)
pub fn pm_lockfile_serialize_aorta_text(lock: Lockfile) -> str
pub fn pm_lockfile_parse_aorta_text(src: str) -> Result<Lockfile, PmError>
pub fn pm_lockfile_encode_aorta(lock: Lockfile) -> Vec<u8>
pub fn pm_lockfile_decode_aorta(buf: [u8]) -> Result<Lockfile, PmError>
pub fn pm_lockfile_inspect_binary(buf: [u8]) -> Result<AortaLockInspectInfo, PmError>
pub fn pm_lockfile_write_with_manifests(path: str, lock: Lockfile, manifests: [Manifest]) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_lockfile_is_legacy_bun_lockb_bytes(buf: [u8]) -> bool
pub fn pm_lockfile_is_legacy_bun_lockb(path: str) -> bool needs { std.sys.Fs }
pub fn pm_lockfile_legacy_bun_lockb_error(path: str) -> PmError
pub fn pm_lockfile_check_legacy_bun_lockb(workspace_root: str) -> Result<(), PmError> needs { std.sys.Fs }

// Binary .ablock sidecar (<0.3ms warm load)
pub fn pm_fingerprint_file(path: str, compute_hash: bool) -> Result<AblockFingerprint, PmError> needs { std.sys.Fs }
pub fn pm_ablock_path(cache_dir: str, workspace_root: str) -> str
pub fn pm_ablock_try_load(sidecar_path: str, expected_paths: [str]) -> Option<Lockfile> needs { std.sys.Fs }
pub fn pm_ablock_save(sidecar_path: str, fingerprints: [AblockFingerprint], lock: Lockfile) -> Result<(), PmError> needs { std.sys.Fs }
```

---

### 4.4 Group 3: `src/pm_registry.blood`, `src/pm_resolver.blood`, and Completed `src/tls13.blood` Narrowing

#### `src/tls13.blood` `needs` Narrowing (Completed)
The former Group 3 prerequisite plan is now implemented in the current tree: `src/tls13.blood` has **zero** `std.sys.Host` needs clauses. Public entry points are narrowed to the specific shareable services they use (`TlsClient.new` at L5347 -> `Random`; `tls_connect_tcp` at L6788 and `tls_https_request` at L6923 -> `Clock, Dns, Net, Random, TlsRoots`), unlocking `std.sys.Thread.spawn` parallel HTTPS workers.

- `TlsConfig.denied_der` already exists (L110) and is threaded into `load_trust_roots` and certificate-chain verification.
- `tls_load_system_roots_cached()` already exists (L4365) and loads OS roots once as `(roots_der, denied_der)`.
- `pm_registry` loads and caches these roots (`pm_tls_roots_load_fast`), shares them into worker `TlsConfig`s, and caches verified chains with `TlsVerifiedChain`.

#### Module 7: `src/pm_registry.blood`
Owns pooled keep-alive HTTP/1.1 + TLS 1.3 client, parallel packument fetcher with ETag disk cache, and zero-temp-file streaming tarball downloader (streaming straight into `Sha512` + `gzip.Decoder` + `TarStreamParser` -> CAS).

```blood
namespace aorta

pub struct TlsRootCache {
    pub roots_der: Vec<Vec<u8>>,
    pub denied_der: Vec<Vec<u8>>,
    pub trust_sha256: Option<[u8; 32]> = .None,
    pub pre_dns_host: str = "",
    pub pre_dns_port: u16 = 0u16,
    pub pre_dns_addrs: Vec<std.sys.SocketAddr> = [],
}

pub struct KeepAliveConn {
    pub scheme: str,
    pub host: str,
    pub port: u16,
    pub raw_fd: i32,
    pub has_tls: bool,
    pub tls: aorta.tls13.TlsClient,
    pub rx_buf: std.bytes.Bytes,
    pub rx_off: u64,
    pub connected: bool,
    pub cached_host: str,
    pub cached_port: u16,
    pub cached_addrs: Vec<std.sys.SocketAddr>,
    pub verified_chains: Vec<aorta.tls13.TlsVerifiedChain>,
    pub fallback_roots_loaded: bool,
    pub meta_dir_ready: bool,
    pub meta_cache_empty: bool,
    pub skip_meta_disk_write: bool = false,
}

pub struct VersionMeta {
    pub version: str,
    pub tarball_url: str,
    pub integrity: str,            // "sha512-..." (or "sha1-..." legacy)
    pub shasum: str,               // hex sha1 fallback
    pub deps: Vec<(str, str)>,
    pub optional_deps: Vec<(str, str)>,
    pub peer_deps: Vec<(str, str)>,
    pub peer_deps_optional: Vec<str>,
    pub bins: Vec<BinEntry>,
    pub engines_node: str,
    pub os_list: Vec<str>,
    pub cpu_list: Vec<str>,
    pub has_install_script: bool,  // preinstall / install / postinstall present
    pub published_iso: str,        // RFC 3339 from packument `time[ver]` when available
    pub deprecated: str,
}

pub struct PackumentSummary {
    pub name: str,
    pub etag: str,
    pub dist_tags: Vec<(str, str)>, // ("latest", "7.8.6")
    pub versions: Vec<VersionMeta>,
    pub filtered: bool = false,
}

pub struct TarballDownloadSpec {
    pub pkg_key: str,
    pub name: str,
    pub version: str,
    pub url: str,
    pub integrity: str,            // mandatory verification before returning/committing
    pub auth_header: Option<str>,
}

pub struct VerifiedTarball {
    pub pkg_key: str,
    pub integrity: str,
    pub entries: Vec<TarEntry>,
    pub compressed_bytes: u64,
    pub unpacked_bytes: u64,
}

pub fn pm_tls_roots_load() -> Result<TlsRootCache, PmError> needs { std.sys.TlsRoots }
pub fn pm_tls_roots_load_fast() -> Result<TlsRootCache, PmError> needs { std.sys.Fs, std.sys.Env, std.sys.TlsRoots }
pub fn pm_cfg_needs_tls(cfg: PmConfig) -> bool
pub fn pm_registry_encode_pkg_name(name: str) -> str // "@scope/pkg" -> "@scope%2fpkg"
pub fn pm_registry_default_tarball_url(registry: str, name: str, version: str) -> str
pub fn pm_keepalive_new() -> KeepAliveConn
pub fn pm_keepalive_close(mut conn: KeepAliveConn) needs { std.sys.Net }
pub fn pm_reg_dns_prefetch_start(host: str, port: u16) -> Option<PmDnsPending> needs { std.sys.Fs, std.sys.Net, std.sys.Clock, std.sys.Random }
pub fn pm_reg_dns_prefetch_finish(move pending: PmDnsPending) -> Option<Vec<std.sys.SocketAddr>> needs { std.sys.Net, std.sys.Poll }
pub fn pm_reg_resolve_addrs_pub(host: str, port: u16) -> Result<Vec<std.sys.SocketAddr>, PmError> needs { std.sys.Fs, std.sys.Net, std.sys.Poll, std.sys.Clock, std.sys.Random, std.sys.Dns }
pub fn pm_reg_flush_meta_write(dw: PmDeferredMetaWrite, mut dir_ready: bool) needs { std.sys.Fs }

// Single-package packument fetch (uses abbreviated Accept header unless `need_time_map` is true, plus ETag cache).
pub fn pm_registry_fetch_packument(
    cfg: PmConfig,
    roots: TlsRootCache,
    pkg_name: str,
    need_time_map: bool,
) -> Result<PackumentSummary, PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }

pub fn pm_registry_fetch_packument_deferred_meta(
    mut conn: KeepAliveConn,
    cfg: PmConfig,
    roots: TlsRootCache,
    pkg_name: str,
    need_time_map: bool,
    hint_spec: str,
) -> (Result<PackumentSummary, PmError>, Option<PmDeferredMetaWrite>)
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }

pub fn pm_registry_fetch_packument_with_conn_hint(
    mut conn: KeepAliveConn,
    cfg: PmConfig,
    roots: TlsRootCache,
    pkg_name: str,
    need_time_map: bool,
    hint_spec: str,
) -> Result<PackumentSummary, PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }

pub fn pm_registry_fetch_packument_with_conn(
    mut conn: KeepAliveConn,
    cfg: PmConfig,
    roots: TlsRootCache,
    pkg_name: str,
    need_time_map: bool,
) -> Result<PackumentSummary, PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }

// Parallel packument batch fetch using `std.sys.Thread.spawn` (resolver pool scaling: default concurrency 8 -> up to 28 TLS workers; explicit concurrency capped at 32) with keep-alive TLS 1.3.
pub fn pm_registry_fetch_packuments_parallel(
    cfg: PmConfig,
    roots: TlsRootCache,
    pkg_names: [str],
    need_time_map: bool,
) -> Result<Vec<PackumentSummary>, PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots, std.sys.Threads }

// Zero-temp-file streaming download on a persistent KeepAliveConn:
// TLS 1.3 recv -> HTTP body -> in-flight Sha512 + gzip.Decoder + TarStreamParser -> SRI verify before returning.
pub fn pm_registry_stream_tarball_verified(
    mut conn: KeepAliveConn,
    roots: TlsRootCache,
    spec: TarballDownloadSpec,
    limits: TarExtractLimits,
) -> Result<VerifiedTarball, PmError>
    needs { std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }

// Direct-to-disk variant used by cold install: streams entries into the per-process stage dir,
// verifies SRI at EOF, then commits/renames and returns CasPackageIndex with `source_dir`.
pub fn pm_registry_stream_tarball_to_dir(
    mut conn: KeepAliveConn,
    roots: TlsRootCache,
    spec: TarballDownloadSpec,
    limits: TarExtractLimits,
    stage_root: str,
) -> Result<(CasPackageIndex, u64), PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots }
```

#### Module 8: `src/pm_resolver.blood`
Owns dependency graph resolution, lockfile->graph conversion, peer/catalog/override/workspace handling, deterministic GVS key computation, `why`, `outdated`, and workspace topological sorting.

```blood
namespace aorta

pub struct ResolvedDepEdge {
    pub alias_name: str,       // key in importer/package dependencies (may differ for npm: alias)
    pub target_node_idx: u64,  // index into ResolvedGraph.nodes (or u64.MAX if workspace link)
    pub workspace_rel: Option<str>, // Some("../core") for workspace:* links
    pub kind: DepKind,
}

pub struct ResolvedNode {
    pub snapshot_key: str,
    pub pkg_key: str,
    pub name: str,
    pub version: str,
    pub integrity: str,
    pub tarball_url: str,
    pub has_bin: bool,
    pub bins: Vec<BinEntry>,
    pub optional: bool,
    pub edges: Vec<ResolvedDepEdge>,
    pub gvs_hash64: u64,
    pub gvs_dir_name: str, // "<sanitized-name>@<version>-<hex16>"
}

pub struct ResolvedImporter {
    pub rel_dir: str,
    pub abs_dir: str,
    pub name: str,
    pub edges: Vec<ResolvedDepEdge>,
}

pub struct ResolvedGraph {
    pub importers: Vec<ResolvedImporter>,
    pub nodes: Vec<ResolvedNode>,
    pub graph_hash: u64,
}

pub struct ResolveOptions {
    pub include_prod: bool,
    pub include_dev: bool,
    pub include_optional: bool,
    pub update_targets: Vec<str>, // empty = preserve existing lockfile resolutions where valid
    pub update_latest: bool,
}

pub fn ResolveOptions.default() -> ResolveOptions

pub struct OutdatedEntry {
    pub pkg_name: str,
    pub importer_rel: str,
    pub current: str,
    pub wanted: str,
    pub latest: str,
    pub kind: DepKind,
}

pub struct WhyChain {
    pub importer_rel: str,
    pub steps: Vec<str>, // ["root@1.0.0", "is-odd@3.0.1", "is-number@6.0.0"]
}

// Fast path: converts an up-to-date Lockfile into ResolvedGraph with zero network calls.
pub fn pm_resolve_from_lockfile(
    cfg: PmConfig,
    manifests: [Manifest],
    lock: Lockfile,
    opts: ResolveOptions,
) -> Result<ResolvedGraph, PmError>

// Full cold resolution + tarball ingest (incremental against `existing_lock` if provided).
pub fn pm_resolve_and_ingest_cold(
    cfg: PmConfig,
    roots: TlsRootCache,
    manifests: [Manifest],
    existing_lock: Option<Lockfile>,
    opts: ResolveOptions,
    preloaded_packs: [PackumentSummary],
    prefetch_tarballs: bool,
    mut gvs_index: GvsIndex,
    build_gvs_inline: bool,
) -> Result<(ResolvedGraph, Lockfile, Map<str, CasPackageIndex>), PmError>
    needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Poll, std.sys.Random, std.sys.TlsRoots, std.sys.Threads }

// Resolution-only wrapper around the cold path.
pub fn pm_resolve_graph(
    cfg: PmConfig,
    roots: TlsRootCache,
    manifests: [Manifest],
    existing_lock: Option<Lockfile>,
    opts: ResolveOptions,
) -> Result<(ResolvedGraph, Lockfile), PmError>
    needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Poll, std.sys.Random, std.sys.TlsRoots, std.sys.Threads }

pub fn pm_res_host_cpu() -> str
pub fn pm_peer_rule_ignore_missing(rules: PeerDependencyRules, peer_name: str) -> bool
pub fn pm_peer_rule_allow_any(rules: PeerDependencyRules, peer_name: str) -> bool
pub fn pm_peer_rule_allowed_range(
    rules: PeerDependencyRules,
    parent_name: str,
    parent_ver: str,
    peer_name: str,
) -> Option<str>
pub fn pm_res_apply_overrides(
    overrides: [(str, str)],
    ancestors: [(str, str)],
    dep_name: str,
    dep_spec: str,
    root_manifest: Option<Manifest>,
) -> str
pub fn pm_compute_gvs_keys(mut graph: ResolvedGraph)
pub fn pm_compute_graph_hash(graph: ResolvedGraph) -> u64
pub fn pm_resolve_why(graph: ResolvedGraph, target_pkg: str) -> Vec<WhyChain>
pub fn pm_resolve_outdated(
    cfg: PmConfig,
    roots: TlsRootCache,
    manifests: [Manifest],
    lock: Option<Lockfile>,
    filter_pkgs: [str],
) -> Result<Vec<OutdatedEntry>, PmError>
    needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots, std.sys.Threads }

// Topological sort of workspace manifests (dependencies before dependents) for `-r run`.
pub fn pm_topo_sort_workspace(manifests: [Manifest]) -> Vec<u64>
```

---

### 4.5 Group 4: `src/pm_store.blood`, `src/pm_cli.blood`, and `src/main.blood` Dispatch Hook

#### Module 9: `src/pm_store.blood`
Owns CAS blobs & `.apkg` indices, GVS directory builder & single binary `index.bin`, O(direct_deps) / isolated / hoisted materializers, hardened `.bin` shims, `.modules.yaml`, and binary `node_modules/.aorta-state`.

```blood
namespace aorta

pub struct CasFileEntry {
    pub rel_path: str,
    pub mode: u32,
    pub size: u64,
    pub sha512_hex: str,
}

pub struct CasPackageIndex {
    pub pkg_key: str,
    pub integrity: str,
    pub bins: Vec<BinEntry>,
    pub has_install_script: bool,
    pub files: Vec<CasFileEntry>,
    pub source_dir: str = "",
}

pub struct GvsIndexEntry {
    pub gvs_hash64: u64,
    pub sri_hash64: u64,
    pub dir_name: str,
    pub bins: Vec<BinEntry>,
    pub flags: u32, // bit 0: has_install_script, bit 1: verified
}

pub struct GvsIndex {
    pub entries: Vec<GvsIndexEntry>, // sorted by gvs_hash64 for O(log N) binary search
    pub dirty: bool,
}

pub struct MaterializeStats {
    pub direct_links: u64,
    pub gvs_hits: u64,
    pub gvs_built: u64,
    pub bin_shims: u64,
    pub packages_with_scripts: Vec<(str, str)>, // (pkg_name, materialized_pkg_dir)
}

pub struct StoreStatus {
    pub store_dir: str,
    pub gvs_dir: str,
    pub cas_packages: u64,
    pub cas_blobs: u64,
    pub gvs_entries: u64,
    pub total_bytes: u64,
    pub corrupt_entries: u64,
}

pub struct StorePruneResult {
    pub removed_gvs: u64,
    pub removed_cas_indexes: u64,
    pub removed_blobs: u64,
    pub freed_bytes: u64,
}

pub fn pm_store_ensure_dirs(cfg: PmConfig) -> Result<(), PmError> needs { std.sys.Fs }

pub struct TarballIngestOutcome {
    pub pkg_key: str,
    pub integrity: str,
    pub file_count: u64,
    pub unpacked_bytes: u64,
    pub bins: Vec<BinEntry>,
    pub has_install_script: bool,
    pub error: Option<PmError>,
}

// CAS operations (shareable Fs only — safe to call directly from worker threads!)
pub fn pm_cas_index_path(store_dir: str, integrity: str) -> str
pub fn pm_cas_blob_path(store_dir: str, sha512_hex: str) -> str
pub fn pm_cas_bin_index_path(store_dir: str) -> str
pub fn pm_cas_bin_index_load(store_dir: str) -> Map<str, CasPackageIndex> needs { std.sys.Fs }
pub fn pm_cas_bin_index_merge_save(store_dir: str, new_entries: Map<str, CasPackageIndex>, store_was_empty: bool) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_cas_has_package(store_dir: str, integrity: str) -> bool needs { std.sys.Fs }
pub fn pm_cas_read_pkg_index(store_dir: str, integrity: str) -> Result<CasPackageIndex, PmError> needs { std.sys.Fs }
pub fn pm_cas_commit_entries(
    store_dir: str,
    pkg_key: str,
    integrity: str,
    entries: [TarEntry],
) -> Result<CasPackageIndex, PmError> needs { std.sys.Fs }
pub fn pm_cas_commit_entries_cached(
    store_dir: str,
    pkg_key: str,
    integrity: str,
    entries: [TarEntry],
    mut sc: PmShardCache,
) -> Result<CasPackageIndex, PmError> needs { std.sys.Fs }

// Streaming direct-to-disk extraction into the per-process stage dir.
pub fn pm_st_stream_extract_begin(stage_root: str, pkg_key: str, integrity_hint: str) -> Result<PmStreamExtractCtx, PmError> needs { std.sys.Fs, std.sys.Clock }
pub fn pm_st_stream_extract_abort(ctx: PmStreamExtractCtx) needs { std.sys.Fs }
pub fn pm_st_stream_extract_flush(mut ctx: PmStreamExtractCtx, mut entries: Vec<TarEntry>) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_st_stream_extract_commit(ctx: PmStreamExtractCtx, final_integrity: str) -> Result<CasPackageIndex, PmError> needs { std.sys.Fs }

// Parallel worker pool: per-worker KeepAliveConn -> direct-extract streaming -> CasPackageIndex (drops entries per-pkg to bound RSS).
pub fn pm_store_fetch_and_ingest_parallel(
    cfg: PmConfig,
    roots: TlsRootCache,
    specs: [TarballDownloadSpec],
) -> Result<Vec<TarballIngestOutcome>, PmError>
    needs { std.sys.Fs, std.sys.Clock, std.sys.Dns, std.sys.Net, std.sys.Random, std.sys.TlsRoots, std.sys.Threads }

// GVS binary index (`~/.aorta/gvs/index.bin`)
pub fn pm_gvs_index_path(gvs_dir: str) -> str
pub fn pm_gvs_index_load(gvs_dir: str) -> GvsIndex needs { std.sys.Fs }
pub fn pm_gvs_index_lookup(idx: GvsIndex, gvs_hash64: u64) -> Option<u64>
pub fn pm_gvs_index_upsert(mut idx: GvsIndex, entry: GvsIndexEntry)
pub fn pm_gvs_index_save(gvs_dir: str, idx: GvsIndex) -> Result<(), PmError> needs { std.sys.Fs }

// Materialization (GVS O(direct_deps) default, plus isolated & hoisted modes)
pub fn pm_st_build_one_gvs_dir(
    store_dir: str,
    gvs_dir: str,
    method: ImportMethod,
    spec: PmStGvsBuildSpec,
) -> PmStGvsBuildOutcome needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock }
pub fn pm_materialize_project_with_cache(
    cfg: PmConfig,
    graph: ResolvedGraph,
    mut gvs_index: GvsIndex,
    lock: Lockfile,
    cas_cache: Map<str, CasPackageIndex>,
) -> Result<MaterializeStats, PmError> needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock, std.sys.Threads }
pub fn pm_materialize_project(
    cfg: PmConfig,
    graph: ResolvedGraph,
    mut gvs_index: GvsIndex,
    lock: Lockfile,
) -> Result<MaterializeStats, PmError> needs { std.sys.Fs, std.sys.FsSys, std.sys.Clock, std.sys.Threads }

// Binary `node_modules/.aorta-state` fast-path (<4ms no-op install)
pub fn pm_state_read_header_flags(cfg: PmConfig) -> Option<(u8, bool, bool, bool, bool)> needs { std.sys.Fs }
pub fn pm_state_is_fresh(
    cfg: PmConfig,
    input_paths: [str],
    include_prod: bool,
    include_dev: bool,
    include_optional: bool,
) -> bool needs { std.sys.Fs }
pub fn pm_state_write(
    cfg: PmConfig,
    graph: ResolvedGraph,
    input_paths: [str],
    include_prod: bool,
    include_dev: bool,
    include_optional: bool,
) -> Result<(), PmError> needs { std.sys.Fs }

// Hardened POSIX `.bin` shim (`command -p` guarded, mode 0o755 via std.sys.set_file_mode)
pub fn pm_write_bin_shim(bin_path: str, rel_target: str, node_path_dir: str) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_write_modules_yaml_with_patterns(node_modules_dir: str, virtual_store_dir: str, linker: NodeLinker, hoist_pattern: [str], public_hoist_pattern: [str]) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_write_modules_yaml(node_modules_dir: str, virtual_store_dir: str, linker: NodeLinker) -> Result<(), PmError> needs { std.sys.Fs }
pub fn pm_run_lifecycle_scripts(
    cfg: PmConfig,
    root_manifest: Manifest,
    packages_with_scripts: [(str, str)],
    node_bin_dir: str,
) -> Result<(Vec<str>, Vec<str>), PmError> needs { std.sys.Fs, std.sys.Env, std.sys.Process }

// Store & cache maintenance
pub fn pm_store_status(cfg: PmConfig) -> Result<StoreStatus, PmError> needs { std.sys.Fs }
pub fn pm_store_prune(cfg: PmConfig) -> Result<StorePruneResult, PmError> needs { std.sys.Fs }
pub fn pm_verify_installed(cfg: PmConfig, lock: Lockfile) -> Result<VerifyReport, PmError> needs { std.sys.Fs }
pub fn pm_cache_list(cache_dir: str) -> Result<Vec<(str, u64)>, PmError> needs { std.sys.Fs }
pub fn pm_cache_clean(cache_dir: str) -> Result<u64, PmError> needs { std.sys.Fs }
```

#### Module 10: `src/pm_cli.blood`
Owns `argv[0]` detection, argument parser, workspace `-F`/`--filter` selector engine, command handlers, and `run_raw_inherit` execution for scripts/`exec`/`dlx`/opted-in lifecycle scripts.

```blood
namespace aorta

@derive(Copy, std.Eq, std.Show)
pub enum PmInvokeMode {
    Aorta,
    Pnpm,
    Pnpx,
    Aubr,
}

@derive(Copy, std.Eq, std.Show)
pub enum PmCommand {
    Install,
    Ci,
    Add,
    Remove,
    Update,
    Run,
    Exec,
    Dlx,
    List,
    Why,
    Outdated,
    Prune,
    StorePath,
    StorePrune,
    StoreStatus,
    ConfigGet,
    ConfigSet,
    ConfigList,
    ConfigDelete,
    Init,
    Pack,
    Verify,
    CacheDir,
    CacheLs,
    CacheClean,
    Migrate,
    MigrateHelp,
    LockfileInspect,
    LockfileHelp,
    Help,
    Version,
}

pub struct FilterSelector {
    pub raw: str,
    pub negated: bool,
    pub include_deps: bool,       // <pkg>...
    pub include_dependents: bool, // ...<pkg>
    pub exclude_self: bool,       // ^... / ...^
    pub is_path: bool,            // ./dir or {./dir}
    pub pattern: str,
}

pub const PM_CLI_VERSION: str = "0.5.0"

pub struct PmCliInvocation {
    pub mode: PmInvokeMode,
    pub command: PmCommand,
    pub positionals: Vec<str>,
    pub passthrough_args: Vec<str>, // after "--" or script args
    pub dir_override: Option<str>,
    pub recursive: bool,
    pub workspace_root_flag: bool,
    pub ignore_workspace_root_check: bool,
    pub filters: Vec<FilterSelector>,
    pub prod_only: bool,
    pub dev_only: bool,
    pub no_optional: bool,
    pub save_prod: bool,
    pub save_dev: bool,
    pub save_optional: bool,
    pub save_peer: bool,
    pub save_exact: bool,
    pub frozen_lockfile: Option<bool>,
    pub prefer_frozen_lockfile: Option<bool>,
    pub lockfile_only: bool,
    pub offline: bool,
    pub prefer_offline: bool,
    pub no_cache: bool,
    pub force: bool,
    pub silent: bool,
    pub json_output: bool,
    pub if_present: bool,
    pub no_sync: bool,
    pub parallel: bool,
    pub no_sort: bool,
    pub stream: bool,
    pub workspace_concurrency: Option<u64>,
    pub reporter: Option<str>,
    pub depth: Option<u64>,
    pub update_latest: bool,
    pub node_linker: Option<NodeLinker>,
    pub import_method: Option<ImportMethod>,
    pub shamefully_hoist: Option<bool>,
    pub min_release_age_sec: Option<u64>,
    pub allow_scripts: bool,
    pub ignore_scripts: Option<bool>,
    pub allow_build_pkgs: Vec<str>,
    pub deny_build_pkgs: Vec<str>,
    pub registry_override: Option<str>,
    pub store_dir_override: Option<str>,
    pub cache_dir_override: Option<str>,
    pub dlx_packages: Vec<str>,
    pub init_yes: bool,
    pub pack_dest: Option<str>,
    pub config_overrides: Vec<(str, str)>,
    pub config_location: str,
    pub lockfile_format: Option<LockfileFormat>,
    pub migrate_from: Option<str> = .None,
    pub output_path: Option<str> = .None,
    pub dry_run: bool = false,
    pub remove_old: bool = false,
    pub force_aorta: Option<bool> = .None,
}

// Production pre-VM entry hook called from `src/main.blood` BEFORE `Vm.new()`.
pub fn pm_try_dispatch_exec(argv0: str, args: [str]) -> Option<u8> needs { std.sys.Host, std.sys.Threads, std.sys.ProcSys, std.sys.FsSys }

// Test-only entry hook (never invokes `execve`).
pub fn pm_try_dispatch(argv0: str, args: [str]) -> Option<u8> needs { std.sys.Host, std.sys.Threads, std.sys.FsSys }

pub fn pm_cli_should_dispatch_aorta(args: [str], cwd: str) -> Option<(PmInvokeMode, Vec<str>)> needs { std.sys.Fs }
pub fn pm_parse_duration_sec(raw: str) -> Option<u64>
pub fn pm_is_node_argv0(argv0: str) -> bool
pub fn pm_format_windows_node_cmd(exe_path: str) -> Result<str, PmError>
pub fn pm_cli_prepare_runtime_shim(force_aorta: bool, explicit_disable: bool, cache_dir: str) -> Result<(Option<str>, Option<str>, Option<str>), PmError> needs { std.sys.Fs, std.sys.Process }
pub fn pm_parse_node_shebang_line(first_line: str) -> Option<Vec<str>>
pub fn pm_detect_file_node_shebang(file_path: str) -> Option<Vec<str>> needs { std.sys.Fs }
pub fn pm_cli_init_project(dir: str, force: bool) -> Result<str, PmError> needs { std.sys.Fs }
pub fn pm_cli_pack_project(dir: str, dest_dir_opt: Option<str>) -> Result<(str, u64, u64), PmError> needs { std.sys.Fs }

pub fn pm_detect_invoke_mode(argv0: str) -> PmInvokeMode
pub fn pm_parse_args(mode: PmInvokeMode, args: [str]) -> Result<PmCliInvocation, PmError>
pub fn pm_parse_filter(raw: str) -> FilterSelector
pub fn pm_filter_workspace(manifests: [Manifest], selectors: [FilterSelector]) -> Vec<u64>

// Executes user script via `/bin/sh -c <cmd>` with `run_raw_inherit` and `node_modules/.bin` on PATH.
pub fn pm_exec_script(
    pkg_dir: str,
    workspace_root: str,
    script_name: str,
    script_cmd: str,
    extra_args: [str],
    pkg_name: str,
    pkg_version: str,
) -> Result<u8, PmError> needs { std.sys.Fs, std.sys.Env, std.sys.Process }

// Executes binary directly via `run_raw_inherit` with `node_modules/.bin` on PATH.
pub fn pm_exec_bin(
    cwd: str,
    workspace_root: str,
    bin_name: str,
    args: [str],
) -> Result<u8, PmError> needs { std.sys.Fs, std.sys.Env, std.sys.Process }
pub fn pm_exec_bin_with_runtime(
    cwd: str,
    workspace_root: str,
    bin_name: str,
    args: [str],
    force_aorta: bool,
    shim_dir: Option<str>,
    shim_node_exe: Option<str>,
    strip_cache_dir: Option<str>,
) -> Result<u8, PmError> needs { std.sys.Fs, std.sys.Env, std.sys.Process }
pub fn pm_exec_script_with_runtime(
    pkg_dir: str,
    workspace_root: str,
    script_name: str,
    script_cmd: str,
    extra_args: [str],
    pkg_name: str,
    pkg_version: str,
    force_aorta: bool,
    shim_dir: Option<str>,
    shim_node_exe: Option<str>,
    strip_cache_dir: Option<str>,
) -> Result<u8, PmError> needs { std.sys.Fs, std.sys.Env, std.sys.Process }
```

#### `src/main.blood` Pre-VM Dispatch Hook
Located in `src/main.blood` inside `cli_main()` immediately after `let args = std.os.args()` (line 466) and **before** both the empty-args banner (line 475) and `let vm = Vm.new()` (line 479):

```blood
priv fn cli_main() -> u8 needs { std.sys.Host, std.sys.Threads, aorta.jit_ffi.JitMem, aorta.jit_os.JitOsSys, aorta.jit_os.JitCall, aorta.RtBloodSyms, std.sys.ProcSys, std.sys.FsSys, std.Unsafe, aorta.cage.CageSys } {
    let args = std.os.args()
    let argv0_raw = match std.os.argv0_bytes() {
        .Some(a0b) => std.text.from_utf8_slice(a0b.view_of()) ?? "aorta",
        .None => "aorta",
    }
    if pm_try_dispatch_exec(argv0_raw, args.view_of()) is .Some(pm_rc) {
        return pm_rc
    }
    if args.len() == 0 && std.sys.Stdio.is_tty(0) {
        let _ = std.sys.Stdio.write_out(std.bytes.of_str("aorta 0.1.0\n").view_of()) ?? ()
        return 0
    }

    let vm = Vm.new()
```

---

## 5. Security Model

Aorta is **secure by default** without sacrificing `pnpm` ergonomics:

1. **Default-Deny Lifecycle Scripts:**
   - `preinstall`, `install`, and `postinstall` scripts inside transitive/direct dependencies NEVER execute by default.
   - Execution is permitted **only** for packages explicitly listed in:
     - `pnpm-workspace.yaml#onlyBuiltDependencies`,
     - `package.json#pnpm.onlyBuiltDependencies`,
     - `package.json#trustedDependencies` (Bun compatibility),
     - CLI `--allow-build=<pkg>` (repeatable) or `--allow-scripts` (all).
   - `--ignore-scripts` and `ignoredBuiltDependencies` / `neverBuiltDependencies` / `--deny-build=<pkg>` always win over allow lists.
   - When scripts are blocked during install, Aorta prints a compact notice listing blocked package names and the exact flag/config needed to approve them.
2. **Mandatory In-Flight SRI SHA-512 Verification:**
   - Every downloaded tarball is hashed in-flight via `std.crypto.Sha512` (or SHA-256/SHA-1 if legacy lockfile lacks SHA-512) and verified against the lockfile/packument SRI **before** committing its `.apkg` index or GVS directory.
   - Any mismatch fails closed (`PmErrorKind.IntegrityMismatch`), leaves zero partial entries in CAS/GVS, and aborts the install.
3. **Supply-Chain Cooldown (`--min-release-age` / `minimumReleaseAge`):**
   - When non-zero, resolver requests full packuments (containing `time[version]` RFC 3339 timestamps), parses each candidate with `std.time.parse_rfc3339`, and skips versions where `(now_unix_sec - published_unix_sec) < min_release_age_sec` unless listed in `minimumReleaseAgeExcludes`.
   - If all matching versions are too new, fails cleanly with `PmErrorKind.ReleaseAgeBlocked` explaining the remaining cooldown duration.
4. **Tarball Path-Traversal & Symlink Escape Defense:**
   - `pm_tar_validate_relpath` rejects absolute paths, `..` segments, NUL bytes, backslash traversal, and Windows drive prefixes before any file is extracted.
   - Symlinks/hardlinks inside tarballs are validated with `pm_validate_symlink_within` so resolved targets can NEVER escape the package root directory.
   - SUID/SGID/sticky bits are stripped (`mode & 0o777`); block/char devices and FIFOs are rejected.
   - Streaming gzip decompression enforces `max_uncompressed_bytes = 256 MiB` and `max_files = 50_000` (zip-bomb defense).
5. **Hardened `.bin` Shims:**
   - POSIX shims resolve `basedir` using `command -p dirname` / `command -p readlink` (matching `pnpm 12.30.1`) so a malicious file in `node_modules/.bin` cannot hijack shell resolution.
6. **Integrity Auditing (`aorta verify`):**
   - Walks the **full dependency graph** (direct, transitive, and `npm:`-aliased packages across GVS, isolated, and hoisted layouts) -> verifies every file's SHA-512 against its `cas_index.bin`/`.apkg` manifest (failing closed if a manifest is missing), verifies `node_modules` & GVS symlinks stay within expected store/workspace roots, and detects unexpected/injected extra files. Exits `0` if clean, `1` with structured report (`--json` supported) on any defect.
7. **TLS 1.3 OS Distrust Enforcement, Fail-Closed macOS Fast-Path & HTTPS Downgrade Protection:**
   - `tls_load_system_roots_fast()` (`src/tls13.blood`) uses `/etc/ssl/cert.pem` **only** on macOS when `SSL_CERT_FILE`, `SSL_CERT_DIR`, and `NODE_EXTRA_CA_CERTS` are unset, `HOME` is non-empty, and `tls_mac_trust_settings_empty("/Library/Security/Trust Settings", "$HOME/Library/Security/Trust Settings")` finds no `.plist` files (case-insensitive) and no non-`NotFound` errors — failing closed to `std.sys.TlsRoots.system_roots()` otherwise so OS-distrusted certificates (`denied_der`) and admin/user CAs are never bypassed.
   - Binds cross-thread `TlsVerifiedChain` cache hits to `(server_name, chain_sha256, trust_sha256, full-chain validity)` while still enforcing live TLS 1.3 `CertificateVerify`, `Finished` MAC, SNI hostname, Name Constraints, expiry, and SPKI blocklist on every handshake, and rejects `https://` -> `http://` redirect downgrades.
8. **State Invalidation & Concurrency Safety:**
   - `.aorta-state` hashes the resolved config fields in `pm_st_compute_config_hash` (linker, `shamefully_hoist`, prod/dev/optional flags, `ignore_scripts`, `allow_all_scripts`, `auto_install_peers`, `min_release_age_sec`, `store_dir`, `gvs_dir`, registry, `min_release_age_excludes`, `allow_build_pkgs`, `deny_build_pkgs`, `scoped_registries`), and bypasses the no-op fast path whenever `--min-release-age > 0` (`src/pm_store.blood:4187-4234`; `src/pm_cli.blood:3594,3617,3678`).
   - Cold streaming extraction stages into per-process unique `<store_dir>/pkgs/.stage-<pid>-<nonce>/` (promoting unclaimed multi-node packages to immutable `<store_dir>/pkgs/<hex24>` and cleaning staging dirs on all exit paths), while `cas_index.bin` and `gvs/index.bin` read-merge-write cycles are serialized via POSIX `flock` (`cas_index.lock` / `gvs/index.lock`) + atomic rename.
   - Transitive packages with permitted lifecycle scripts in GVS mode localize both the built package and its ancestor chain under `node_modules/.aorta/` so dependents resolve to the project-local built copy.

---

## 6. Testing & Benchmark Plan

### 6.1 Unit Test Suites (`src/pm_*_tests.blood`)
All unit tests run remotely via `offrig --ro -- blood test src/<file>_tests.blood` (one target per run):

| Test File | Key Assertions |
| --- | --- |
| `src/pm_semver_tests.blood` | Full semver parse/compare, prerelease precedence, `^`/`~`/hyphen/X-range/`\|\|`, `max_satisfying`, `npm:` aliases, `workspace:*`/`^`/`~`. |
| `src/pm_yaml_tests.blood` | Block/flow maps & sequences, single/double quotes, comments, round-trip of `pnpm-lock.yaml` v9.0 fixtures (single-pkg & monorepo). |
| `src/pm_tar_tests.blood` | USTAR, PAX long paths (>100 chars), GNU LongName, chunked streaming feed (1-byte & 4 KiB chunks), `..` & `/etc/passwd` & symlink-escape rejection, `pm_tar_create_gzip` round-trip. |
| `src/pm_config_tests.blood` | `.npmrc` parsing + `${ENV}` interpolation + scoped registries, `pnpm-workspace.yaml` (`enableGlobalVirtualStore` & `virtualStoreType`, `catalog`, `catalogs`, `overrides`), precedence order, `package.json` read/update/fast-script-scan. |
| `src/pm_security_tests.blood` | SRI SHA-512/256/1 pass/fail, default-deny vs `onlyBuiltDependencies`/`trustedDependencies`/`--allow-build`/`--ignore-scripts`, RFC 3339 `--min-release-age` boundary cases, symlink escape detection. |
| `src/pm_lockfile_tests.blood` | Byte-for-byte `pnpm-lock.yaml` v9.0 serialization match against baseline samples, v6 read, `package-lock.json` v3 read/write, `bun.lock` JSONC read/write, `.ablock` binary round-trip & mtime/size invalidation. |
| `src/pm_registry_tests.blood` | Loopback HTTP/1.1 keep-alive reuse, chunked transfer decoding, 302 redirect, ETag 304 cache hit, parallel worker thread fetch (verifies narrowed `tls13.blood` `needs`), streaming gzip+tar+SRI mismatch abort. |
| `src/pm_resolver_tests.blood` | Diamond resolution, peer dep auto-install & disambiguation keys, `workspace:*` + `catalog:` + `overrides`, platform `os`/`cpu` filtering, `why` chains, deterministic GVS hash stability, workspace topo sort. |
| `src/pm_store_tests.blood` | CAS deduplication, `index.bin` binary read/write & lookup, O(direct_deps) GVS symlinks, `isolated` & `hoisted` & `--shamefully-hoist`, `.aorta-state` fresh/stale transitions, `.bin` shim mode `0o755` & `command -p`, `store prune`. |
| `src/pm_cli_tests.blood` | `argv[0]` detection (`pnpm`, `pnpx`, `aube`, `aubr`, `aorta`), script shorthand vs existing file safety guard, all CLI flags, `-F`/`--filter` selectors (`...`, `^`, `{./dir}`, `!`). |

### 6.2 End-to-End Test Suite (`tools/test_pm_e2e.py`)
Runs against compiled `target/aorta` binary using a deterministic local mock registry server; live `registry.npmjs.org` and live pnpm round-trip tests are enabled by default and skipped with `--offline-only`:
1. Single-package & monorepo (`workspace:*`, `catalog:`, `catalogs`, `overrides`) install -> verify `node -e "require(...)"` AND ESM `import(...)` pass.
2. Bidirectional pnpm `install` / `--frozen-lockfile` round-trip on `pnpm-lock.yaml` v9.0 with both tools (and monorepo round-trip).
3. Multi-lockfile migration: install cleanly from existing `package-lock.json` v3 and `bun.lock` v2.
4. Lifecycle & workspace commands: `add`, `remove`, `update`, `list`, `why`, `outdated`, `prune`, `run`, `exec`, `dlx`, `pack`, `init`, `config`, `store path|status|prune`, `pm cache`, `migrate`, `lockfile inspect`, `-r`, `-F`.
5. Security E2E: default-deny blocks malicious `postinstall`; `--allow-build` runs it; `--min-release-age` rejects brand-new mock version; tampering a CAS/GVS file makes `aorta verify` exit `1`; tar with `../escape` fails closed.
6. Symlink `argv[0]` parity: symlinks `pnpm -> aorta`, `pnpx -> aorta`, `aubr -> aorta` dispatch cleanly; existing Aorta JS commands (`aorta -e "1+1"`, `aorta app.js`) remain 100% unaffected.

### 6.3 Head-to-Head Benchmark Suite (`tools/bench_pm.py`)
Runs locally on Apple Silicon (release build `BLOOD_JOBS=2 BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta`) using the exact sequential `os.wait4()` methodology from `aorta-pm-baseline-bench.md`:
- Compares `aorta` vs `pnpm 12.30.1`, `bun 1.5.0`, `aube 2.13.0`, and `aubr` on identical **Small (5)**, **Medium (86)**, **Large (270)**, and **Monorepo (2 ws + 6 ext)** fixtures.
- Measures **Wall Median (ms)**, **User+Sys CPU (ms)**, and **Peak RSS (MiB)** across:
  1. Warm install (`--frozen-lockfile`, empty `node_modules`, warm store)
  2. No-op install (up-to-date `node_modules`)
  3. Isolated cold install (fresh `HOME`/store/cache per run)
  4. Script run (`true` and `node -e "console.log(1)"`)
  5. Monorepo warm install & `-r run ping`
- Exits nonzero if any benchmark run is not `OK`; baseline targets are displayed in reports for comparison, not enforced as a regression gate (`tools/bench_pm.py:1302-1304,1490,1521`).

---

## 7. Historical Wave 6B Benchmarks & Final Status (`cdf63d2`)

Historical record only: these measurements and verification results were recorded for Wave 6B (`cdf63d2`, Blood v0.0.23 era) and do not describe current `0.5.0` / Blood `0.0.28` measurements.

Measured on Apple Silicon (`macOS-27.2.1-arm64`, 8 CPUs, `BLOOD_CPU=native blood build --opt 3 --lto thin` at `cdf63d2`) using fair sequential `os.wait4()` timing across 5 runs (1 warmup), full dataset in `/Users/ianpascoe/src/hq/ops/reports/aorta-pm-bench-final.md` (124/124 rows `OK` and post-run verified; `aube_gvs` run with `--enable-global-virtual-store` and `verify_gvs_active()` enforced).

### Wave 6 Highlights (`cdf63d2` — 16/16 Undefeated Sweep)
- **Parallel `isolated` & `hoisted` linking (`fclonefileat`/hardlinks):** `pm_st_materialize_hoisted` (O(N) deterministic primary selection with pre-created `@scope` dirs) and `pm_st_materialize_isolated` (per-worker unique `snap_dir` under pre-created `node_modules/.pnpm`) use macOS `std.sys.FsSys.fclonefileat` via `pm_st_try_clone_dir` (clean fallback on `EEXIST`/unsupported FS), joining all workers before sequential conflict nesting, symlinks, and `.bin` shims. On `warm/large` (270 pkgs), `aorta_hoisted` (**111.70 ms**, down from 809.14 ms) and `aorta_isolated` (**122.10 ms**, down from 715.83 ms) both beat `bun` (`134.16 ms`), `pnpm` (`227.09 ms`), and `aube_local` (`349.51 ms`) even without GVS.
- **Zero-compromise macOS Trust Settings fast-path:** `tls_load_system_roots_fast()` + fail-closed `tls_mac_trust_settings_empty` cut `cold_npm/medium` to **358.24 ms** (beating `bun` `435.97 ms` by 77.73 ms!) and `cold_npm/small` to **134.83 ms `isolated` / 136.29 ms `gvs`** (matching/edging `bun` `134.84 ms` in 100% pure-Blood TLS 1.3!).

| Workload | Best Aorta Variant | Aorta Wall (ms) | CPU (ms) | Peak RSS (MiB) | `node_modules` (KB) | Fastest Competitor Wall (ms) | Speedup vs Fastest |
| --- | --- | ---: | ---: | ---: | ---: | --- | ---: |
| `cold_mock/medium_100` | `aorta_hoisted` (`gvs`: 46.59) | **44.48** | 129.26 | 9.34 (`gvs`: 9.14) | 2824 (`gvs`: **8**) | `bun` (53.88 ms / 13.27 MiB) | **1.21x** |
| `cold_mock/large_300` | `aorta_hoisted` (`gvs`: 127.75) | **119.99** | 380.19 | 12.70 (`gvs`: 12.31) | 8456 (`gvs`: **8**) | `bun` (141.53 ms / 14.03 MiB) | **1.18x** |
| `cold_npm/small` | `aorta_isolated` (`gvs`: 136.29) | **134.83** | 45.02 | 13.20 (`gvs`: 13.12) | 692 (`gvs`: **13**) | `bun` (134.84 ms / 14.06 MiB) | **1.00x (#1)** |
| `cold_npm/medium` | `aorta_gvs` | **358.24** | 322.08 | 28.95 | **9** | `bun` (435.97 ms / 27.48 MiB) | **1.22x (-77.7 ms)** |
| `warm/small` (5 pkgs) | `aorta_gvs` | **5.34** | **3.67** | **4.55** | **13** | `bun` (14.55 ms / 9.12 MiB) | **2.72x** |
| `noop/small` | `aorta_isolated` (`gvs`: 3.80) | **3.77** | **2.53** | **3.75** | 692 (`gvs`: **13**) | `bun` (12.69 ms / 9.28 MiB) | **3.37x** |
| `warm/medium` (86 pkgs) | `aorta_gvs` | **5.28** | **3.80** | **5.14** | **9** | `bun` (27.70 ms / 9.22 MiB) | **5.25x** |
| `noop/medium` | `aorta_gvs` | **3.67** | **2.47** | **3.78** | **9** | `bun` (12.15 ms / 9.20 MiB) | **3.31x** |
| `warm/large` (270 pkgs) | `aorta_gvs` | **6.73** | **5.21** | **5.98** | **30** | `pnpm_gvs` (69.90 ms), `aube_gvs` (78.76 ms) | **10.39x** |
| `noop/large` | `aorta_hoisted` (`gvs`: 3.81) | **3.81** | **2.53** | **3.75** | 86556 (`gvs`: **30**) | `bun` (17.22 ms / 9.20 MiB) | **4.52x** |
| `run/true` | `aorta_gvs` | **5.86** | **4.16** | **1.62** | — | `pnpm` (18.89 ms), `bun` (19.98 ms), `aubr` (20.16 ms) | **3.22x** |
| `run/node_echo` | `aorta_gvs` | **35.74** | **32.50** | 50.92 | — | `pnpm` (50.23 ms), `aubr` (51.13 ms), `bun` (52.18 ms) | **1.41x** |
| `monorepo/warm` | `aorta_gvs` | **5.84** | **4.27** | **4.95** | **21** | `bun` (13.59 ms), `aube_gvs` (38.93 ms) | **2.33x** |
| `monorepo/r_run` | `aorta_hoisted` (`gvs`: 68.03) | **67.81** | **64.47** | 51.98 | — | `aube_local` (93.57 ms), `aube_gvs` (94.54 ms), `bun` (96.22 ms), `pnpm` (105.94 ms) | **1.38x** |
| `add_rm/add` | `aorta_gvs` | **7.83** | **4.93** | **6.64** | — | `bun` (11.83 ms), `aube_gvs` (47.97 ms), `pnpm` (61.28 ms) | **1.51x** |
| `add_rm/rm` | `aorta_gvs` | **5.52** | **3.91** | **5.11** | — | `bun` (12.43 ms), `aube_gvs` (38.73 ms), `pnpm` (58.58 ms) | **2.25x** |

*Non-PM bare baselines: `bare_sh` (`5.42 ms` / `2.85 ms` CPU / `2.05 MiB`) and `bare_node` (`32.63 ms` / `29.80 ms` CPU / `50.84 MiB`).*

**Historical Final Verification Status (Wave 6B @ `cdf63d2`):**
- **Pure-Blood Compliance:** `git diff main..cdf63d2 -- package.blood csrc/` is empty; zero new FFI/extern symbols or non-Blood runtime dependencies.
- **Unit Tests (offrig):** `blood check` PASS; 25/25 unit suites (333+ tests, 0 failures; all 11 PM+TLS suites **76/76 PASS**).
- **End-to-End Suite (Apple Silicon `--opt 3 --lto thin`):** **41/41 PASS** (`0 failed`, `0 skipped`); root checkout `/Users/ianpascoe/src/aorta/target/aorta` rebuilt.
- **Independent Adversarial Reviews:** Wave 5C resolved all 5/5 `P0` and 6/7 `P1` (`P1-4` resolved in `1a63585`). **Wave 6B (`cdf63d2`):** **`PASS WITH NITS`** — **0 `P0` / 0 `P1` / 2 `P2` nits**, Pure-Blood `PASS`, Benchmark Fairness `PASS` (124/124 `OK`).
