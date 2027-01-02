# Aorta — High-Performance ECMAScript Engine in Blood

ECMAScript engine in Blood `v0.0.28`: NaN-boxed 64-bit `Val`, register bytecode VM, Shapes, ICs, packed dense arrays, and Blood-native ARM64/x86_64 JITs, targeting V8-level compliance (V8 `mjsunit`) and 10x lower peak RSS/CPU than JSCore. Module map: `docs/agents/module-layout.md`; setup, CI, and PR rules: `CONTRIBUTING.md`; release recipe: `docs/agents/release-build.md`.

## Build, test, and offload

- Check local Mac load first (`uptime`, `vm_stat`, active builds); run targeted `blood check`, `blood test src/<file>_tests.blood`, and builds locally when headroom is free (`BLOOD_JOBS=2` when sharing the machine; keep serial benchmarks clean with no concurrent heavy builds). Compiler: `~/.local/bin/blood` (`export PATH="$HOME/.local/bin:$PATH"`).
- Offload heavy or full-suite sweeps with bare `offrig --ro -- ...` (uses the configured default rig; never pass `--rig`), e.g. `offrig --ro -- blood check` or `offrig --ro -- sh -c 'blood build --opt 1 --lto off -o target/aorta && python3 tools/v8_runner.py --binary target/aorta --suite core'`. `offrig.toml` sets `[resources] memory_mib = 16384` and `[sync] git_max_bytes = 268435456` (a memory-guard kill means raising `memory_mib`).

## Blood v0.0.28 syntax rules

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
