# Aorta

**Aorta** (`aorta`) is a high-pressure ECMAScript (JavaScript) engine written in the [Blood](https://github.com/anomalyco/blood) programming language (`v0.0.23`) — featuring a 64-bit NaN-boxed value representation, hidden classes (`Shape`) with monomorphic inline caches, a register-based bytecode VM, an adaptive mark-sweep GC, lazy built-in materialization, an ES2025 RegExp engine, and a **pure-Blood ARM64 optimizing JIT + OSR hot-loop compiler** with NEON 2D vectorization.

- **Single native binary:** `1.9 MB` (`target/aorta`, Apple Silicon arm64)
- **Codebase:** `56,183` lines across 31 Blood modules + a 95-line `MAP_JIT`/W^X C trampoline ([csrc/jit_mem.c](csrc/jit_mem.c))
- **Unit tests:** `151/151` passing (Daytona Linux x86_64) + `11/11` native Apple Silicon ARM64 JIT tests passing

## Benchmarks vs JavaScriptCore (`jsc`) on Apple Silicon

Measured via `python3 tools/bench_vs_jsc.py --aorta target/aorta --runs 3` against macOS `/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc` (all 10/10 benchmarks produce identical stdout):

| Benchmark | Aorta (ms) | JSC (ms) | Speedup | Aorta (MB) | JSC (MB) | Mem Ratio | Aorta (GIns) | JSC (GIns) | CPU Ratio |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `01_startup` | 4.56 | 13.36 | **2.93x** | 1.25 | 5.83 | **4.66x** | 0.016 | 0.066 | **4.11x** |
| `02_fib` (`fib(35)`) | 27.21 | 61.17 | **2.25x** | 1.28 | 7.55 | **5.89x** | 0.292 | 0.980 | **3.35x** |
| `03_sieve` (20×100k) | 14.46 | 23.06 | **1.59x** | 2.16 | 24.11 | **11.18x** | 0.132 | 0.188 | **1.42x** |
| `04_mandelbrot` (600²) | 17.10 | 42.77 | **2.50x** | 1.33 | 8.97 | **6.75x** | 0.086 | 0.244 | **2.85x** |
| `05_int_loop` (50M) | 8.51 | 35.79 | **4.21x** | 1.30 | 8.09 | **6.24x** | 0.079 | 0.340 | **4.32x** |
| `06_prop_ic` (5M) | 7.59 | 19.90 | **2.62x** | 1.36 | 9.06 | **6.67x** | 0.056 | 0.193 | **3.42x** |
| `07_array_ops` (10×200k) | 7.72 | 17.91 | **2.32x** | 4.09 | 17.11 | **4.18x** | 0.065 | 0.178 | **2.74x** |
| `08_json` (30×500 obj) | 8.19 | 15.53 | **1.90x** | 2.42 | 8.45 | **3.49x** | 0.079 | 0.098 | **1.23x** |
| `09_gc_churn` (60×50k) | 7.27 | 18.64 | **2.56x** | 1.77 | 31.89 | **18.06x** | 0.049 | 0.147 | **2.99x** |
| `10_fp_pi` (20M) | 14.53 | 32.66 | **2.25x** | 1.55 | 8.50 | **5.49x** | 0.077 | 0.230 | **2.98x** |
| **GEOMEAN** | | | **2.44x** | | | **6.45x** | | | **2.75x** |

## V8 `mjsunit` Compliance

Measured against `v8/v8` `test/mjsunit` via `python3 tools/v8_runner.py` (with `mjsunit.js`, `// Files:`, and `// Flags:` support):

| V8 `mjsunit` Suite / Directory | Passed / Total | Pass Rate | Crashes |
| :--- | ---: | ---: | ---: |
| **`standard` (all non-V8-embedder tests)** | **2,263 / 2,852** | **79.3%** | **0** |
| `math-sum-precise` | 11 / 11 | **100.0%** | 0 |
| `es7` | 10 / 10 | **100.0%** | 0 |
| `third_party` | 2 / 2 | **100.0%** | 0 |
| `weakrefs` | 55 / 56 | **98.2%** | 0 |
| `regexp` | 7 / 8 | **87.5%** | 0 |
| `es9` | 12 / 14 | **85.7%** | 0 |
| `regress` | 1,372 / 1,686 | **81.4%** | 0 |
| `<root>` (core language & built-ins) | 418 / 522 | **80.1%** | 0 |
| `es8` | 8 / 10 | **80.0%** | 0 |
| `harmony` | 162 / 218 | **74.3%** | 0 |
| `es6` | 206 / 304 | **67.8%** | 0 |

## Architecture

- **Value & Strings** ([src/value.blood](src/value.blood), [src/string.blood](src/string.blood)): IEEE-754 quiet NaN-boxed 64-bit `Val` (`i32` Smi, `f64` preserving `-0.0` and canonical `NaN`, specials/hole, 32-bit arena IDs); dual ASCII/WTF-8+UTF-16 `StringPool` with `wyhash` interning.
- **Objects, Shapes & GC** ([src/shape.blood](src/shape.blood), [src/object.blood](src/object.blood), [src/heap.blood](src/heap.blood)): Hidden-class transition graph with lazy `index_map` above 8 properties, monomorphic `InlineCache`, dense packed arrays, O(1) hash-indexed `JsMap`/`JsSet`, and adaptive mark-sweep GC with immediate dead buffer reclamation.
- **Frontend & Bytecode** ([src/lexer.blood](src/lexer.blood), [src/ast.blood](src/ast.blood), [src/parser.blood](src/parser.blood), [src/bytecode.blood](src/bytecode.blood), [src/compiler.blood](src/compiler.blood)): Full ES2025 lexer, arena-indexed AST, recursive-descent + Pratt parser (including `using`/`await using`, classes/private fields/static blocks, destructuring, generators, async/await, optional chaining, modules, V8 `%Intrinsic` syntax), and fixed-width 64-bit register bytecode compiler.
- **Register VM & Lazy Built-ins** ([src/vm.blood](src/vm.blood), [src/builtins_core.blood](src/builtins_core.blood), [src/regexp_engine.blood](src/regexp_engine.blood), [src/json_engine.blood](src/json_engine.blood), [src/date_math.blood](src/date_math.blood), [src/uri_num.blood](src/uri_num.blood)): `@overflow(wrap)` register dispatch loop with Smi/IC/dense-array fast paths, suspendable generators, all 13 `Proxy` traps, microtask queue, ES2025 `/v` Unicode Sets & property-escape RegExp VM, zero-DOM `JSON`, exact `BigInt`-backed Number formatting, and 10 on-demand lazy built-in groups.
- **Pure-Blood ARM64 JIT + OSR** ([src/arm64_asm.blood](src/arm64_asm.blood), [src/jit_arm64.blood](src/jit_arm64.blood), [src/jit_ffi.blood](src/jit_ffi.blood), [csrc/jit_mem.c](csrc/jit_mem.c)): Function-entry `Int32Pure` (shrink-wrapped TRE recursion, 4× unrolled wrapping reductions) & `Float64Pure` (2-lane NEON `2D` escape-time vectorization) plus `Int32Loop` & `Float64Loop` OSR hot-loop compilation with scalar-promoted IC slots, hoisted bounds/tag checks, and sound deopt bailouts back to the VM.

## Usage

```sh
# Build release binary
BLOOD_CPU=native blood build --opt 3 -o target/aorta

# Evaluate inline JS or files
./target/aorta -e 'print("hello from aorta", 6 * 7)'
./target/aorta bench/02_fib.js

# Run unit tests (or offload to Daytona via offrig)
offrig --rig daytona --ro -- blood test

# Run V8 mjsunit compliance sweep (on Daytona)
offrig --rig daytona --ro -- python3 tools/v8_runner.py --binary target/aorta --suite standard --jobs 4 --timeout 2

# Run head-to-head Apple Silicon benchmark vs JSCore
python3 tools/bench_vs_jsc.py --aorta target/aorta --runs 3
```
