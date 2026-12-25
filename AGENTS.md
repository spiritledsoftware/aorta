# BloodJS — High-Performance ECMAScript Engine in Blood

BloodJS is an ECMAScript (JavaScript) engine written in Blood (`v0.0.23`), targeting:
1. **Speed faster than JavaScriptCore (`jsc`)** via NaN-boxed 64-bit `Val`, register-based bytecode VM, hidden classes (Shapes), inline caches (ICs), packed dense arrays, and a **Blood-native ARM64 JIT compiler**.
2. **V8-level compliance**, continuously tracked against V8's `mjsunit` suite (`~/src/v8-tests/test/mjsunit`).
3. **10x lower memory (peak RSS / footprint) and CPU utilization** than JSCore via compact arena-indexed `Vec` heaps, zero-RC Blood data structures, and lean startup.

## Blood v0.0.23 Quick Reference (Critical Rules)
- Compiler binary: `~/.local/bin/blood` (ensure `export PATH="$HOME/.local/bin:$PATH"`).
- **Inner loop:** `blood test -k <filter>` (incremental, fast!).
- **Release binary:** `BLOOD_CPU=native blood build --opt 3 --lto thin -o target/bloodjs`.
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
  - In `package.blood`, `src: "src"` means all `.blood` files live under `src/`. Every file starts with `namespace bloodjs` (or `namespace bloodjs.<submod>`).

## Module Layout (`src/`)
- `src/value.blood` (`namespace bloodjs`): NaN-boxed 64-bit `Val` (`u64`), tag helpers, canonical NaN, `i32`/`f64`/bool/null/undefined/hole/string/object/symbol/bigint encoding & IEEE-754 conversions.
- `src/string.blood` (`namespace bloodjs`): UTF-8/ASCII fast-path + UTF-16 code-unit `JsString`, interned `AtomTable` (`wyhash`).
- `src/shape.blood` (`namespace bloodjs`): Hidden Classes (`Shape`), property attributes (`writable`, `enumerable`, `configurable`, getter/setter), transition graph, inline cache structs.
- `src/object.blood` (`namespace bloodjs`): `JsObject`, `ObjKind` (Plain, Array, Function, NativeFn, BoundFn, RegExp, Date, Error, Map, Set, WeakMap, WeakSet, Promise, Generator, TypedArray, ArrayBuffer, DataView, Proxy, Arguments, BoxedPrimitive), dense packed `elements: Vec<Val>`.
- `src/heap.blood` (`namespace bloodjs`): Arena heap (`objects`, `strings`, `symbols`, `bigints`, `shapes`, `functions`, `upvalues`, `regexps`, `maps`, `sets`, `buffers`, `promises`, `generators`) + mark-sweep GC with free lists.
- `src/lexer.blood` (`namespace bloodjs`): Full ES2024 lexer (template strings, regex-vs-div mode, BigInt, numeric separators, unicode escapes, optional `--allow-natives-syntax`).
- `src/ast.blood` & `src/parser.blood` (`namespace bloodjs`): Recursive-descent + Pratt parser with ASI, strict mode, classes, private fields, destructuring, generators, async/await, optional chaining, modules.
- `src/bytecode.blood` & `src/compiler.blood` (`namespace bloodjs`): Register-based bytecode ISA (32-bit/64-bit packed instructions, IC slots, exception handler tables, scope analysis, TDZ, closures, peephole superinstruction fusion).
- `src/vm.blood` (`namespace bloodjs`): Register bytecode VM with `@overflow(wrap)`, inline caches, prototype chain lookup, ES abstract operations (`ToPrimitive`, `ToNumber`, `ToString`, `ToPropertyKey`, `AbstractEquality`, `StrictEquality`, `SameValue`, `SameValueZero`), microtask queue, exception unwinding.
- `src/builtins_*.blood` (`namespace bloodjs`): Modular built-ins (`builtins_core.blood`, `builtins_object.blood`, `builtins_array.blood`, `builtins_string.blood`, `builtins_math_num.blood`, `builtins_json.blood`, `builtins_regexp.blood`, `builtins_collections.blood`, `builtins_typedarray.blood`, `builtins_date.blood`, `builtins_promise.blood`, `builtins_proxy.blood`).
- `src/jit_ffi.blood` + `csrc/jit_mem.c`: Minimal `MAP_JIT` / W^X / icache / trampoline FFI layer.
- `src/jit_arm64.blood` (`namespace bloodjs`): Pure-Blood ARM64 machine code emitter, type-speculative register allocator, hot-loop/hot-function JIT compiler with inline caches, packed array fast paths, direct JS-to-JS calls, and clean deoptimization back to VM.
- `src/main.blood` (`namespace bloodjs`): CLI (`bloodjs [-e CODE] [--allow-natives-syntax] [--no-jit] [FILE...]`).
