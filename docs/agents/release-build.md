# Release Build (PGO + ThinLTO)

`.github/workflows/release.yml` is the canonical source of truth for release builds across platforms (macOS, Linux, Windows); if the recipe below drifts, follow the workflow.

Mac ARM64 two-stage ThinLTO + PGO recipe (training workload written by `tools/pgo_train.py` on top of `tools/pgo_workload.js`):

1. Instrumented build:

   ```sh
   BLOOD_CC=clang BLOOD_CPU=apple-m1 BLOOD_JOBS=2 blood build --opt 3 --lto thin --pgo generate="$PWD/target/pgo-stage1" -o target/aorta-pgo-gen
   ```

2. Train and collect profiles:

   ```sh
   python3 tools/pgo_train.py --binary target/aorta-pgo-gen --profraw-dir target/pgo-profraw
   ```

3. Merge profiles:

   ```sh
   xcrun llvm-profdata merge -o target/pgo-merged.profdata target/pgo-profraw/*.profraw
   ```

4. Optimized build with profiles:

   ```sh
   BLOOD_CC=clang BLOOD_CPU=apple-m1 BLOOD_JOBS=2 blood build --opt 3 --lto thin --pgo use="$PWD/target/pgo-merged.profdata" -o target/aorta
   ```
