# Aorta — High-Performance ECMAScript Engine in Blood

Aorta is an ECMAScript (JavaScript) engine written in Blood (`v0.0.28`), targeting:
1. **Speed faster than JavaScriptCore (`jsc`)** via NaN-boxed 64-bit `Val`, register-based bytecode VM, hidden classes (Shapes), inline caches (ICs), packed dense arrays, and **Blood-native ARM64 & x86_64 JIT compilers**.
2. **V8-level compliance**, continuously tracked against V8's `mjsunit` suite (`~/src/v8-tests/test/mjsunit`).
3. **10x lower memory (peak RSS / footprint) and CPU utilization** than JSCore via compact arena-indexed `Vec` heaps, zero-RC Blood data structures, and lean startup.

## Blood v0.0.28 Quick Reference & Load-Aware Offloading
- Check local Mac load first (`uptime`, `vm_stat`, active builds).
- Run targeted `blood check`, `blood test`, and builds locally when headroom is free (e.g. `BLOOD_JOBS=2` when sharing the machine; keep serial benchmarks clean with no concurrent heavy builds).
- Offload via bare `offrig --ro -- ...` (uses the configured default rig; never pass `--rig`) only when local CPU/RAM is saturated or for heavy parallel/full-suite sweeps (e.g., full V8 `mjsunit` / Node sweeps):
  - `offrig --ro -- blood test src/<file>_tests.blood`
  - `offrig --ro -- blood check`
  - `offrig --ro -- sh -c 'blood build --opt 1 --lto off -o target/aorta && python3 tools/v8_runner.py --binary target/aorta --suite core'`
- Local compiler binary (when needed): `~/.local/bin/blood` (`export PATH="$HOME/.local/bin:$PATH"`).
- **Release binary (Mac ARM64, two-stage ThinLTO + PGO, per `.github/workflows/release.yml`):** `BLOOD_CC=clang BLOOD_CPU=apple-m1 BLOOD_JOBS=2 blood build --opt 3 --lto thin --pgo generate="$PWD/target/pgo-stage1" -o target/aorta-pgo-gen`, then `python3 tools/pgo_train.py --binary target/aorta-pgo-gen --profraw-dir target/pgo-profraw`, `xcrun llvm-profdata merge -o target/pgo-merged.profdata target/pgo-profraw/*.profraw`, and `BLOOD_CC=clang BLOOD_CPU=apple-m1 BLOOD_JOBS=2 blood build --opt 3 --lto thin --pgo use="$PWD/target/pgo-merged.profdata" -o target/aorta`.
- **Syntax rules:**
  - `//` and `///` comments ONLY (`/* */` is a syntax error!).
  - NO `let mut` — `let x: u64 = 0` is mutable by default! `mut` is only for params (`mut vm: Vm`) and call sites (`foo(mut vm)`).
  - NO `as` casts — use `.to_u64()`, `.to_i64()`, `.to_i32()`, `.to_u32()`, `.to_u8()`, `.to_f64()`.
  - NO `Vec.first()`, `Vec.last()`, `Vec.iter()`, `Map.iter()`. Use `v[i]`, `v.get_view(i)`, `for x in v`, `for i in 0..v.len()`, `m.for_each { k, v => ... }`.
  - Use `@overflow(wrap)` on functions doing wrapping/VM arithmetic so overflow checks don't slow hot loops or trap on JS 32-bit bitwise ops!
  - Use `.Some(x)`, `.None`, `.Ok(x)`, `.Err(e)` (never bare `Some`/`None`).
  - Use `if x is .Some(v)` / `let .Some(v) = x else { ... }`.
  - No `Clone` in `@derive(...)` — `.clone()` is structural. Use `@derive(Copy, Eq)` for bit-copy structs/enums.
  - Mark private helpers `priv fn` and public API `pub fn`.
  - `std.f64.to_bits(x)` / `std.f64.from_bits(bits)` are zero-cost `@intrinsic("bitcast")`.
  - `std.BigInt` is built into stdlib. `std.utf16` is built into stdlib. `std.f64.{sin,cos,tan,asin,acos,atan,atan2,hypot,exp,exp2,expm1,ln,log1p,log2,log10,pow,cbrt,sinh,cosh,tanh,sqrt,floor,ceil,trunc,round}` are built in!
  - In `package.blood`, `src: "src"` means all `.blood` files live under `src/`. Every file starts with `namespace aorta` (or `namespace aorta.<submod>`).

## Module Layout (`src/`)
- `src/value.blood` (`namespace aorta`): NaN-boxed 64-bit `Val` (`u64`), tag helpers, canonical NaN, `i32`/`f64`/bool/null/undefined/hole/string/object/symbol/bigint encoding & IEEE-754 conversions.
- `src/string.blood` (`namespace aorta`): UTF-8/ASCII fast-path + UTF-16 code-unit `JsString`, `StringPool` open-addressed interning table (`wyhash`).
- `src/shape.blood` (`namespace aorta`): Hidden Classes (`Shape`), property attributes (`writable`, `enumerable`, `configurable`, getter/setter), transition graph, inline cache structs.
- `src/object.blood` (`namespace aorta`): `ObjCell` (64-byte cell with `s0`..`s3` inline slots), `ObjKind` (Plain, Array, Function, NativeFn, BoundFn, RegExp, Date, Error, Map, Set, WeakMap, WeakSet, Promise, Generator, TypedArray, ArrayBuffer, DataView, Proxy, Arguments, BoxedBool, BoxedNum, BoxedStr, BoxedSym, BoxedBigInt), `LargeButterfly` array backing.
- `src/heap.blood` (`namespace aorta`): `Heap` (`StringPool strings`, `ShapeTable shapes`, `aorta.cage.ObjCellCage objects`, butterfly chunks, closures/upvalues, maps/sets, buffers, promises, proxies, symbols, bigints, regexps) + generational mark-sweep GC with nursery, card table, incremental marking/sweeping, and free lists.
- `src/cage.blood` (`namespace aorta.cage`): Cross-OS `CageSys` VM service + fixed-base 4 GiB `ObjCellCage` and 256 MiB `CageCardTable`.
- `src/rw_pool.blood` (`namespace aorta`): Separate-RW anonymous memory pool for ICs, call-site records and 4-way mega cache (never `MAP_JIT`/`PROT_EXEC`).
- `src/watchpoint.blood` (`namespace aorta`): `WatchpointSet` invalidation states/actions for shape and prototype IC guards.
- `src/lexer.blood` (`namespace aorta`): Full ES2024 lexer (template strings, regex-vs-div mode, BigInt, numeric separators, unicode escapes, optional `--allow-natives-syntax`).
- `src/ast.blood` & `src/parser.blood` (`namespace aorta`): Recursive-descent + Pratt parser with ASI, strict mode, classes, private fields, destructuring, generators, async/await, optional chaining, modules.
- `src/bytecode.blood` & `src/compiler.blood` (`namespace aorta`): Register-based bytecode ISA (32-bit/64-bit packed instructions, IC slots, exception handler tables, scope analysis, TDZ, closures, peephole superinstruction fusion).
- `src/vm.blood` (`namespace aorta`): Register bytecode VM with `@overflow(wrap)`, inline caches, prototype chain lookup, ES abstract operations (`ToPrimitive`, `ToNumber`, `ToString`, `ToPropertyKey`, `AbstractEquality`, `StrictEquality`, `SameValue`, `SameValueZero`), microtask queue, exception unwinding.
- `src/builtins_core.blood` (`namespace aorta`): ECMAScript standard library + lazy ECMA-402 `Intl`; alongside `src/date_math.blood` (Date math/parse/format), `src/uri_num.blood` (URI + number parsing/formatting), `src/json_engine.blood` (JSON.parse/stringify), `src/regexp_engine.blood` (RegExp compiler/NFA VM), and `src/web_http.blood` (native WHATWG Headers/Request/Response arena).
- `src/ts_strip.blood` (`namespace aorta.ts`): Line-preserving TypeScript type stripper (`.ts`, `.mts`, `.cts`, `.tsx`).
- `src/wasm_engine.blood` (`namespace aorta.wasm`) & `src/wasm_js.blood` (`namespace aorta`): WebAssembly 1.0 MVP validator/interpreter + ARM64 baseline JIT and `globalThis.WebAssembly` / JS-String Builtins API.
- `src/tls13.blood` (`namespace aorta.tls13`): Pure-Blood TLS 1.3 client/server + X.509 verification.
- `src/node_hooks.blood`, `src/node_core.blood`, `src/node_fs_util.blood`, `src/node_net_crypto.blood`, `src/node_net_http.blood`, `src/node_stream.blood`, `src/node_crypto.blood`, `src/node_tls_ws.blood`, `src/node_zlib.blood`, `src/node_child_process.blood` (`namespace aorta`): Event loop, CJS/ESM loader, `fs`/`assert`/`util`/`url`, crypto/zlib/child_process/stream, net/http/https/dns, tls/WebSocket/http2/dgram, OS-threaded `worker_threads`.
- `src/pm_cli.blood`, `src/pm_config.blood`, `src/pm_lockfile.blood`, `src/pm_registry.blood`, `src/pm_resolver.blood`, `src/pm_security.blood`, `src/pm_semver.blood`, `src/pm_store.blood`, `src/pm_tar.blood`, `src/pm_yaml.blood` (`namespace aorta`): Pure-Blood package manager (CLI + workspace DAG runner + pre-VM `argv[0]` dispatch, config, lockfiles, registry, resolver, security, semver, store, tar, YAML).
- `src/jit_os.blood` (`namespace aorta.jit_os`): Pure-Blood cross-OS JIT primitives (`JitOsSys`, `JitCall`), executable allocation, `MAP_JIT` / `pthread_jit_write_protect_np` W^X toggles, icache flush, stack limits.
- `src/jit_ffi.blood` (`namespace aorta.jit_ffi`): Shared JIT layouts/constants (`JitBaselineCtx`, `NativeCodeBlock`, `CallLinkInfo`, `StrHot`, ...) and raw memory helpers.
- `src/jit_ir.blood` (`namespace aorta.jit`): Architecture-neutral `CompiledBaselineFn`, `BaselineAnalysis`, `DataIcFeedback`, liveness/capture masks and loop/function dataflow analyzers shared across backends.
- `src/jit_rt_blood.blood` (`namespace aorta`): Pure-Blood `@c_fn` JIT runtime helpers (Date ISO formatting, etc.).
- `src/jit_opt.blood` (`namespace aorta.jit`): Architecture-neutral Tier-2 optimizing JIT CFG-SSA IR, Maglev KNA, GVN/CSE, LICM and live-range register allocator.
- `src/jit_ssa.blood` (`namespace aorta.jit`) & `src/jit_ssa_opt.blood`: 2-mode speculative SSA IR (`OptMode.T2Fast`/`T3Deep`), stackmaps, and multi-frame delta-VLQ deopt tables.
- `src/arm64_asm.blood` (`namespace aorta.arm64`): ARM64 machine code assembler + `JitPool` `MAP_JIT` code buffer; `src/jit_baseline_arm64.blood`, `src/jit_opt_arm64.blood`, `src/jit_ic_stubs_arm64.blood`, `src/jit_regexp_arm64.blood`: ARM64 baseline/optimizing/IC-stub/RegExp JIT backends.
- `src/x86_64_asm.blood` (`namespace aorta.x86_64`): x86_64 machine code assembler supporting System V AMD64 and Windows x64 ABIs; `src/jit_baseline_x86_64.blood`, `src/jit_opt_x86_64.blood`, `src/jit_ic_stubs_x86_64.blood`, `src/jit_regexp_x86_64.blood`: x86_64 baseline/optimizing/IC-stub/RegExp JIT backends.
- `src/jit_regexp.blood` (`namespace aorta.jit`): Native RegExp JIT frontend and arch dispatch.
- `csrc/jit_mem.c` (28 lines) + `csrc/proc_exit.c` (11 lines): only C code (`aorta_jit_raw_slice_ptr`, `aorta_jit_clear_cache`, `aorta_jit_cur_sp`, `aorta_proc_exit`); `src/proc_exit.blood` exposes the `AortaExit` service for clean `process.exit()`.
- `src/main.blood` (`namespace aorta`): CLI (`aorta [-e CODE] [-p CODE] [--allow-natives-syntax] [--expose-gc] [--module] [--no-jit] [FILE...] [-- ARGS...]`, plus `aorta [--aorta | --no-aorta] <command> ...` package manager dispatch).
