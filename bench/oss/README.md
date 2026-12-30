# Aorta OSS Workload Benchmarks

Third-party reproducibility suite for Aorta (`tools/bench_oss.py` + `bench/oss/`).
It exercises real npm packages and targeted JavaScript workloads under identical
inputs, with strict byte-for-byte stdout parity against Node.js.

## Workloads (11)

| Workload | Script / Command | What it tests |
| :--- | :--- | :--- |
| `rw01_tsc_opencode_project` | `tsc --noEmit -p tsconfig.json` | Real TypeScript type-check of pinned `opencode-adaptive-thinking` project |
| `rw02_ts_transpile` | `rw02_ts_transpile.mjs` | TypeScript compiler API: module load + `createSourceFile` + AST walk + `transpileModule` on ~220 KB generated TS fixture |
| `rw03_acorn_parse` | `rw03_acorn_parse.mjs` | Acorn parsing `lodash.js` (~500 KB real JS bundle) into an AST |
| `rw04_prettier_format` | `rw04_prettier_format.mjs` | Prettier formatting an ~80 KB TypeScript fixture |
| `rw05_zod_validate` | `rw05_zod_validate.mjs` | Zod nested object/array/regex/email/enum schema validation over 8,000 order records |
| `rw06_marked_md` | `rw06_marked_md.mjs` | Marked Markdown-to-HTML rendering of a ~300 KB document (450 repeated sections) |
| `rw08_hono_app` | `rw08_hono_app.mjs` | Hono app with middleware, 12 GET routes and a POST route; 3,000 `app.request()` JSON calls |
| `rw09_ajv_validate` | `rw09_ajv_validate.mjs` | Ajv JSON Schema compilation + 50,000 valid/invalid object validations |
| `rw10_lodash_cjs` | `rw10_lodash_cjs.cjs` | CommonJS `require("lodash")` + `groupBy`/`orderBy`/`cloneDeep`/`uniqBy` over 10,000 rows |
| `micro_06_poly_shapes_class` | `micro/06_poly_shapes_class.mjs` | Polymorphic property access across 4 class shapes (200,000 objects x 5 passes) + methods |
| `micro_14_math_date_url` | `micro/14_math_date_url.mjs` | 1.5M iterations of `Math.sqrt`/`Math.sin`/`Math.floor`/`Math.imul`, 40k `Date.toISOString()`, 40k `new URL()` parses |

## Pinned dependencies

`bench/oss/package.json` pins exact versions (no `^`/`~` ranges):

| Package | Version |
| :--- | :--- |
| `acorn` | `8.19.2` |
| `ajv` | `8.21.0` |
| `hono` | `5.0.6` |
| `lodash` | `4.18.1` |
| `marked` | `18.4.4` |
| `prettier` | `3.10.3` |
| `typescript` | `5.9.3` |
| `yaml` | `2.9.1` |
| `zod` | `4.6.7` |

The `rw01` project is cloned from
`https://github.com/ian-pascoe/opencode-adaptive-thinking.git` at the exact pinned
commit `719bbd76a4bef4e60ef5848638df57ae8f82c404`; setup also ensures `@types/node`
is installed so `tsc --noEmit` matches Node.js output.

Generated assets (ignored by git): `bench/oss/node_modules/`,
`bench/oss/.fixtures/10_ts_strip_large.ts`,
`bench/oss/.repos/opencode-adaptive-thinking/`, and lockfiles.

## Running

```bash
# One-time setup: install pinned deps, generate the TS fixture, clone pinned repo
python3 tools/bench_oss.py --setup

# Full benchmark (aorta, aorta_nojit, bun, node; 3 runs per workload, 1 tsc run)
python3 tools/bench_oss.py

# Useful flags
python3 tools/bench_oss.py --runtimes aorta,bun,node --runs 5 --tsc-runs 2
python3 tools/bench_oss.py --runtimes node --runs 1 --tsc-runs 1
python3 tools/bench_oss.py --only rw02_ts_transpile,rw03_acorn_parse
python3 tools/bench_oss.py --aorta target/aorta --trace-jit-stats
python3 tools/bench_oss.py --json bench/oss-results.json
```

`--setup` and `--setup-only` prepare assets and exit. Benchmark runs require
setup assets to exist and fail loudly if any are missing.

## Methodology

- **Direct binary resolution:** `mise which <name>` followed by `os.path.realpath`,
  falling back to `shutil.which` + `os.path.realpath`, bypassing shim latency.
  `--aorta <path>` overrides the Aorta binary; otherwise `target/aorta` is used if
  present, else resolved `aorta`.
- **Sequential runs:** workloads, runtimes and repetitions execute sequentially
  (no parallel benchmarking interference). Medians are reported for wall time and
  peak RSS; `--runs` controls normal workloads and `--tsc-runs` controls `rw01`.
- **Timing and memory:** `/usr/bin/time -l` on macOS and `/usr/bin/time -v` on
  Linux capture wall time (ms) and peak RSS (MB). Empty startup (`-e ";"`) is
  measured separately per selected runtime.
- **Strict stdout parity:** every run of every selected runtime is compared
  byte-for-byte against Node.js stdout for the same workload (Node is invoked as
  the parity oracle even when not listed in `--runtimes`). Any stdout mismatch or
  non-zero exit/timeout causes a non-zero script exit code.
- **JIT stats:** `--trace-jit-stats` forwards the flag to Aorta invocations,
  extracts `[jit-stats]` lines from stderr separately from `/usr/bin/time`
  output, displays them, and stores them in JSON.
- **Optional JSON:** `--json <path>` writes machine-readable results including
  system info, runtime versions, startup measurements, per-workload medians,
  stdout parity status, and summary geomeans/totals.
