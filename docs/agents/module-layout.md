# Module Layout

Read when locating a subsystem or adding a module.

## `src/`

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
- `src/jit_ssa.blood` (`namespace aorta.jit`) & `src/jit_ssa_opt.blood`: 2-mode speculative SSA IR (`OptMode.T2Fast`/`T3Deep`), stackmaps, and multi-frame delta-VLQ deopt tables.
- `src/jit_lir.blood`, `src/jit_codebuf.blood`, & `src/jit_codegc.blood` (`namespace aorta.jit`): Target-neutral SoA LIR + linear-scan regalloc, 64 MiB split hot/cold `SplitRxPool` code buffers, per-function Code GC, and unified `OsrEntryTable`.
- `src/arm64_asm.blood` (`namespace aorta.arm64`): ARM64 machine code assembler + `JitPool` `MAP_JIT` code buffer; `src/jit_baseline_arm64.blood`, `src/jit_emit_arm64.blood`, `src/jit_ic_stubs_arm64.blood`, `src/jit_regexp_arm64.blood`: ARM64 baseline/LIR-optimizing/IC-stub/RegExp JIT backends.
- `src/x86_64_asm.blood` (`namespace aorta.x86_64`): x86_64 machine code assembler supporting System V AMD64 and Windows x64 ABIs; `src/jit_baseline_x86_64.blood`, `src/jit_emit_x86_64.blood`, `src/jit_ic_stubs_x86_64.blood`, `src/jit_regexp_x86_64.blood`: x86_64 baseline/LIR-optimizing/IC-stub/RegExp JIT backends.
- `src/jit_regexp.blood` (`namespace aorta.jit`): Native RegExp JIT frontend and arch dispatch.
- `csrc/jit_mem.c` (47 lines) + `csrc/proc_exit.c` (11 lines): only C code (`aorta_jit_raw_slice_ptr`, `aorta_jit_clear_cache`, `aorta_jit_cur_sp`, `aorta_proc_exit`); `src/proc_exit.blood` exposes the `AortaExit` service for clean `process.exit()`.
- `src/main.blood` (`namespace aorta`): CLI (`aorta [-e CODE] [-p CODE] [--allow-natives-syntax] [--expose-gc] [--module] [--no-jit] [FILE...] [-- ARGS...]`, plus `aorta [--aorta | --no-aorta] <command> ...` package manager dispatch).

## `tools/`

- `tools/bench_oss.py`: Reproducible 11-workload OSS benchmark suite comparing Aorta with Bun and Node.js on real npm packages and micro-workloads.
- `tools/bench_pm.py`: Head-to-head package-manager benchmark harness for Aorta PM vs pnpm, bun, aube, and aubr using a local mock registry.
- `tools/bench_release.py`: Public-release benchmark suite (startup, runtime, compute, servers) comparing Aorta with Bun and Node.js.
- `tools/bench_vs_jsc.py`: Head-to-head Aorta vs JSCore (and optional Bun) micro/JetStream benchmark harness with stdout parity checks.
- `tools/bench_vs_node.py`: Head-to-head Aorta vs Node.js runtime benchmark harness (speed, peak memory footprint, CPU instructions).
- `tools/http_load.c`: Zero-dependency POSIX multi-threaded HTTP/1.1 keep-alive load generator used by `tools/bench_release.py`.
- `tools/node_runner.py`: Parallel Node.js official test suite compliance runner for Aorta.
- `tools/pgo_train.py`: Deterministic, self-contained PGO training harness emitting unique `.profraw` profiles per run.
- `tools/pgo_workload.js`: Deterministic, self-contained PGO training workload exercising the full engine surface without network access.
- `tools/prod_smoke.ts`: Production drop-in smoke suite for native TypeScript and Node/Bun/Deno APIs.
- `tools/test_pm_e2e.py`: End-to-end compatibility and security test suite for Aorta PM against a local mock registry.
- `tools/v8_runner.py`: Parallel V8 `mjsunit` compliance test runner for Aorta.
