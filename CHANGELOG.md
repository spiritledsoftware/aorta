# Changelog

## [0.5.0](https://github.com/spiritledsoftware/aorta/compare/v0.4.0...v0.5.0) (2026-12-29)


### Features

* **jit:** arch-neutral 100%-coverage BaselineVal JIT, libm Math OSR, and SOTA hardening (ARM64 + x86_64) ([#42](https://github.com/spiritledsoftware/aorta/issues/42)) ([b228074](https://github.com/spiritledsoftware/aorta/commit/b2280747fb7e403c2085d069e1dfd556ec9c9dcc))
* **jit:** Tier-2 Optimizing JIT Part 1 — CFG-SSA, Maglev KNA, live-range RegAlloc & 4B VLQ deopt (Round 3 PR B) ([#49](https://github.com/spiritledsoftware/aorta/issues/49)) ([ac1238d](https://github.com/spiritledsoftware/aorta/commit/ac1238dd39618fba157a7671b7825426c80a2a7a))
* **jit:** Tier-2 Part 2 — JS-to-JS inlining, polymorphic callee splitting & IC fast paths (Round 3 PR C) ([#52](https://github.com/spiritledsoftware/aorta/issues/52)) ([1d7dcbd](https://github.com/spiritledsoftware/aorta/commit/1d7dcbd005d1b78afb4dd45c7cd71886876fcc32))
* **jit:** Tier-2 Part 3 — allocation sinking, RangeAnalysis BCE & inline dense array/typeof/mod (Round 3 PR D) ([#56](https://github.com/spiritledsoftware/aorta/issues/56)) ([78338f1](https://github.com/spiritledsoftware/aorta/commit/78338f1bcec9d3ec98ebecb76c60df97ab4a4593))


### Bug Fixes

* **jit,vm:** fix ajv JIT HOF depth double-count and tsc CJS require GC/JIT stall ([#39](https://github.com/spiritledsoftware/aorta/issues/39)) ([3d9d756](https://github.com/spiritledsoftware/aorta/commit/3d9d756eb354e8bd64a22a191ee04ae855dc1b33))


### Performance

* **gc,heap:** Major GC pacing, fast plain-object sweep & obj_hot footprint relief (Round 4 PR 2) ([#61](https://github.com/spiritledsoftware/aorta/issues/61)) ([958333c](https://github.com/spiritledsoftware/aorta/commit/958333c2b7238ecd50bfec5d5d89d9566237fe52))
* **gc:** O(1) _asyncId sweep guard, nursery refill & major-GC pacing (Round 3 Wave 4A) ([#54](https://github.com/spiritledsoftware/aorta/issues/54)) ([38ecd78](https://github.com/spiritledsoftware/aorta/commit/38ecd78af429a2db27a15ec127bbe4141d319c04))
* **heap,jit:** ElementsKind, inline JIT nursery alloc & AllocSite pre-tenuring (Round 3 PR E2) ([#53](https://github.com/spiritledsoftware/aorta/issues/53)) ([af7beb0](https://github.com/spiritledsoftware/aorta/commit/af7beb0121ac4399fe693e5aaf7a521ba046c57c))
* **jit,gc:** inline 4-slot storage, generational GC, zero-yield nursery allocs & O(1) upvalues (Round 3 Wave 1) ([#45](https://github.com/spiritledsoftware/aorta/issues/45)) ([6043981](https://github.com/spiritledsoftware/aorta/commit/60439818f39cd0f49055e40eb312f4e73a2900de))
* **jit:** add symmetrical ARM64 & x86_64 native RegExp JIT (Round 3 Wave 2A) ([#43](https://github.com/spiritledsoftware/aorta/issues/43)) ([731621d](https://github.com/spiritledsoftware/aorta/commit/731621dec7ea3347f409775db32776c8af0cd971))
* **jit:** eliminate OP_CALL_METHOD yield storms & C-fast builtins (Round 3 Wave 4B) ([#57](https://github.com/spiritledsoftware/aorta/issues/57)) ([1ecf49a](https://github.com/spiritledsoftware/aorta/commit/1ecf49aa8aa675f23114f8ab8a60462ae728b13a))
* **jit:** eliminate slow-op ctx copy churn and HOF Vm-parking memmove (Round 3 PR A) ([#50](https://github.com/spiritledsoftware/aorta/issues/50)) ([37fed00](https://github.com/spiritledsoftware/aorta/commit/37fed00dc249b18d2462d75410341aed61870344))
* **jit:** Round 4 PR 1 — Tier-2 Codegen & RegAlloc Overhaul ([#60](https://github.com/spiritledsoftware/aorta/issues/60)) ([f8f50dc](https://github.com/spiritledsoftware/aorta/commit/f8f50dc28a9c98818adc568b198f20cfe9bbf424))
* **jit:** slash Tier-2 deopt thrash & add 4-way poly IC/inlining (Round 3 Wave 4D) ([#58](https://github.com/spiritledsoftware/aorta/issues/58)) ([39072b6](https://github.com/spiritledsoftware/aorta/commit/39072b6fcc2a61e78187ef630a8512a282cd7d09))
* **jit:** zero-stack-map fn_slow_op bridge, 16B EntryFrame Call ABI, CallLinkInfo & shared IC stubs (Round 3 Wave 3A) ([#48](https://github.com/spiritledsoftware/aorta/issues/48)) ([8d0390b](https://github.com/spiritledsoftware/aorta/commit/8d0390b27ecc81fbe798a4de4d53ebedd52068b2))
* **regexp-jit:** ARM64 NEON nibble-TBL, x86_64 SSE2, Boyer-Moore lookahead & capture fixes (Round 3 Wave 2B) ([#46](https://github.com/spiritledsoftware/aorta/issues/46)) ([903f318](https://github.com/spiritledsoftware/aorta/commit/903f318e84b72b5cc7592d5496f8ddb7768da21b))
* **regexp,date:** add 128-bit ASCII masks, fused greedy/lazy ops, word-set lookup, and branchless ISO formatting ([#41](https://github.com/spiritledsoftware/aorta/issues/41)) ([41e1a15](https://github.com/spiritledsoftware/aorta/commit/41e1a1505e3059780c458252098a2eb05fef0f80))
* **regexp,string:** zero-copy SlicedString RegExp, cached rope flatten & expanded JIT (Round 3 Wave 4E) ([#55](https://github.com/spiritledsoftware/aorta/issues/55)) ([09b67c3](https://github.com/spiritledsoftware/aorta/commit/09b67c38228c400e229ca6256ddd40b5f6fe67cc))
* **runtime,jit:** SlicedString, flat Map/Set, 0-alloc AsyncResume & Shape.enum_keys (Round 3 Wave 2B) ([#47](https://github.com/spiritledsoftware/aorta/issues/47)) ([f37f999](https://github.com/spiritledsoftware/aorta/commit/f37f9999366a0c45aa874b39c3181bf41f28ed3e))
* **vm,compiler,builtins:** add OP_SWITCH_IMM, ESM binding IC, string IC, MegamorphicCache, and sort JIT ([#40](https://github.com/spiritledsoftware/aorta/issues/40)) ([00eced6](https://github.com/spiritledsoftware/aorta/commit/00eced66732abf2333dbe4b8e402419de1140e0d))
* **vm,jit:** route getters/HOFs to JIT, zero-cost TRY (-98.2% yields) & OSR exit (Round 3 Wave 4C) ([#59](https://github.com/spiritledsoftware/aorta/issues/59)) ([4f5b22b](https://github.com/spiritledsoftware/aorta/commit/4f5b22be6ace1297e8fa503fb3b2cef44ff0cea2))
* **vm,llint:** zero-copy Vm parking & 24KB L1i threaded assembly interpreter (Round 3 PR E1) ([#51](https://github.com/spiritledsoftware/aorta/issues/51)) ([79b4955](https://github.com/spiritledsoftware/aorta/commit/79b4955aca9a3cf950ecb88757832fceb7122767))


### Documentation

* **site:** clean up slop copy and polish site, docs, and README ([#37](https://github.com/spiritledsoftware/aorta/issues/37)) ([6c12248](https://github.com/spiritledsoftware/aorta/commit/6c122481225293b8f63f4738b453e53f26ded4fc))
* **site:** front-and-center real-world benchmarks and v0.4.0 updates ([#35](https://github.com/spiritledsoftware/aorta/issues/35)) ([0b981ad](https://github.com/spiritledsoftware/aorta/commit/0b981ad7fffe9a9dc721aba078434023c4cabdb6))
* **site:** replace private repos with public OSS benchmarks ([#38](https://github.com/spiritledsoftware/aorta/issues/38)) ([fda3593](https://github.com/spiritledsoftware/aorta/commit/fda3593dcba841afa6c771874c13bef6c25d03b2))

## [0.4.0](https://github.com/spiritledsoftware/aorta/compare/v0.3.0...v0.4.0) (2026-12-27)


### Features

* **pm:** add --aorta / --no-aorta force-runtime flag and node shim ([#30](https://github.com/spiritledsoftware/aorta/issues/30)) ([a459376](https://github.com/spiritledsoftware/aorta/commit/a4593760092b4af726db1daa17df3453adef1f16))


### Performance

* **builtins:** optimize collections/RegExp/Array HOFs and fix ajv native call depth ([#29](https://github.com/spiritledsoftware/aorta/issues/29)) ([bc94d63](https://github.com/spiritledsoftware/aorta/commit/bc94d632e96599234188b9e67babda978a9e3a15))
* **esm:** beat Bun on ESM barrel imports via lazy barrels, caching, and lazy ESM compilation ([#25](https://github.com/spiritledsoftware/aorta/issues/25)) ([706babc](https://github.com/spiritledsoftware/aorta/commit/706babc41e8f608fb2c05ac3ab0542e70fce3d73))
* **frontend,cjs:** fix TS object return types, linearize strip/parse/compile, and add CJS lazy compile & unified caches ([#32](https://github.com/spiritledsoftware/aorta/issues/32)) ([b4ea286](https://github.com/spiritledsoftware/aorta/commit/b4ea2865a528f7cb948265ca21d892efcd2526b1))
* **jit,vm:** tune JIT warmup, enable re-entrant JIT, add 4-shape PICs, and lift try/catch ban ([#33](https://github.com/spiritledsoftware/aorta/issues/33)) ([5eb764b](https://github.com/spiritledsoftware/aorta/commit/5eb764bbe112f06d4f5e8c4a8612b77a4c0ee666))
* **jit:** extract arch-neutral JIT IR, fix OSR bailouts, and add TypedArray/hash/DenseObjArray OSR ([#24](https://github.com/spiritledsoftware/aorta/issues/24)) ([e98cb8a](https://github.com/spiritledsoftware/aorta/commit/e98cb8a1b075e60fc4e80caa6b98e8ba224a738a))
* **node:** linear streaming zlib, fast AES, and zero-copy stream buffers ([#28](https://github.com/spiritledsoftware/aorta/issues/28)) ([dfa383d](https://github.com/spiritledsoftware/aorta/commit/dfa383da740931f87529e452bd8daecf6992e581))
* **string,gc:** add Rope/ConsString and fix pinned-string & JSON shape leaks ([#31](https://github.com/spiritledsoftware/aorta/issues/31)) ([df8c1dd](https://github.com/spiritledsoftware/aorta/commit/df8c1dd320c751f1e1f7697da269c6462807a9ad))

## [0.3.0](https://github.com/spiritledsoftware/aorta/compare/v0.2.1...v0.3.0) (2026-12-27)


### Features

* **jit:** add native x86_64 JIT compiler backend (Linux SysV + Windows x64) ([#21](https://github.com/spiritledsoftware/aorta/issues/21)) ([52317bb](https://github.com/spiritledsoftware/aorta/commit/52317bbdeca0ffe19d1cafa10c6c5eaf45bf42a6))
* **pm:** native pnpm/bun/npm lockfile support and aorta migrate ([#22](https://github.com/spiritledsoftware/aorta/issues/22)) ([598562d](https://github.com/spiritledsoftware/aorta/commit/598562d4c4349ce50f793d70c1a3dc2160d0ae79))

## [0.2.1](https://github.com/spiritledsoftware/aorta/compare/v0.2.0...v0.2.1) (2026-12-27)


### Bug Fixes

* **pm:** resolve site dogfood gaps (resolver, pnpm v12 lockfile, isolated store, allowBuilds) ([#18](https://github.com/spiritledsoftware/aorta/issues/18)) ([8d1d6d2](https://github.com/spiritledsoftware/aorta/commit/8d1d6d28ea41d12eb01eadec7bf44bc2c6dec285))

## [0.2.0](https://github.com/spiritledsoftware/aorta/compare/v0.1.0...v0.2.0) (2026-12-27)


### Features

* **pm:** add 100% pure-Blood drop-in pnpm package manager ([#12](https://github.com/spiritledsoftware/aorta/issues/12)) ([8f8e30f](https://github.com/spiritledsoftware/aorta/commit/8f8e30febe852bc4c39bca4ebb954f1174abce37))

## 0.1.0 (2026-12-26)


### Features

* add landing page and docs site with Alchemy deploy ([#4](https://github.com/spiritledsoftware/aorta/issues/4)) ([1ae027a](https://github.com/spiritledsoftware/aorta/commit/1ae027aec202061979d0fb48454939ebcde50a46))
* add release-please, release workflow, curl installer, Homebrew tap, and npm package ([#7](https://github.com/spiritledsoftware/aorta/issues/7)) ([b1ceaed](https://github.com/spiritledsoftware/aorta/commit/b1ceaedfe1787ce763b5c32a6fede7d134a7c918))
* add Windows x64 build and runtime support ([#8](https://github.com/spiritledsoftware/aorta/issues/8)) ([e68c276](https://github.com/spiritledsoftware/aorta/commit/e68c276a629b991bb61de3f8fe87c87ac60a08f5))


### Performance

* beat Bun across all 36 benchmarks on speed, RAM, and CPU (Waves 20-22) ([#9](https://github.com/spiritledsoftware/aorta/issues/9)) ([db101c6](https://github.com/spiritledsoftware/aorta/commit/db101c69d39e8352ae9d8cff81e785b42cde1f05))


### Documentation

* rewrite README for public launch ([#5](https://github.com/spiritledsoftware/aorta/issues/5)) ([ee96d1f](https://github.com/spiritledsoftware/aorta/commit/ee96d1f5b3da6468740794244936419d9c5a3682))
