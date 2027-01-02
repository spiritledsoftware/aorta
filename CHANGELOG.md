# Changelog

## [0.6.0](https://github.com/spiritledsoftware/aorta/compare/v0.5.0...v0.6.0) (2027-01-02)


### Features

* **gc:** add concurrent old-gen marking, SIMD card scan & parallel remark/sweep (Wave 3D) ([#119](https://github.com/spiritledsoftware/aorta/issues/119)) ([c510afa](https://github.com/spiritledsoftware/aorta/commit/c510afa7f7b35a1366053cccdeb4fa8d3e3879ef))
* **heap,jit:** fixed-base 4 GiB ObjCell cage, concurrent-GC metadata & CAGE_BASE lowering (Wave 2A-1) ([#111](https://github.com/spiritledsoftware/aorta/issues/111)) ([cb70ffd](https://github.com/spiritledsoftware/aorta/commit/cb70ffd1499cd319244bfc7f2f28cc7fac99c0ef))
* **heap,shape,jit:** move proto into Shape, unified Cell+BF bump nursery & 3-4 insn WB (Wave 2A-2) ([#113](https://github.com/spiritledsoftware/aorta/issues/113)) ([86694c0](https://github.com/spiritledsoftware/aorta/commit/86694c0ea5aaab75381ddde4a55ef60dd0c61619))
* **jit,shape,vm:** separate-RW DataIC, compiled IC stubs, 4-way mega cache, WatchpointSet & COW Shape (Wave 2B) ([#114](https://github.com/spiritledsoftware/aorta/issues/114)) ([02d9a5b](https://github.com/spiritledsoftware/aorta/commit/02d9a5b6275a5c56a9a743e412753b0170d10cc9))
* **jit,vm:** direct typed Blood RT, pure-Blood jit_os & shrink csrc/jit_mem.c to 28 LOC (Wave 2C) ([#115](https://github.com/spiritledsoftware/aorta/issues/115)) ([60ddc0c](https://github.com/spiritledsoftware/aorta/commit/60ddc0c02aedce1f1939d82a2d9278594a22943d))
* **jit:** add 2-mode SoA L1-&gt;L2 speculative SSA, poly-8/ICScript inlining, D6 sinking & stackmaps (Wave 3A-1) ([#118](https://github.com/spiritledsoftware/aorta/issues/118)) ([3f9868d](https://github.com/spiritledsoftware/aorta/commit/3f9868d67ca22201f1c8da320908a2caf6b0e612))
* **jit:** add 64 MiB split hot/cold CodeBuf, slab RX pool & ARM64/x64 veneers (Wave 3B-CodeBuf) ([#121](https://github.com/spiritledsoftware/aorta/issues/121)) ([3d94194](https://github.com/spiritledsoftware/aorta/commit/3d9419487947eedeb8e2ffbb6134aeb6e484130c))
* **jit:** add native CallFrame ABI, entry trampolines, FP-chain GC walker & D6 upvalues (Wave 1B) ([#106](https://github.com/spiritledsoftware/aorta/issues/106)) ([26f0ca6](https://github.com/spiritledsoftware/aorta/commit/26f0ca691cd45067bf62a6f9058fcf0d7c0bb5ef))
* **jit:** add persistent background Tier-3 (.T3Deep) compiler thread & BgPlanRoots (Wave 3C) ([#152](https://github.com/spiritledsoftware/aorta/issues/152)) ([679281f](https://github.com/spiritledsoftware/aorta/commit/679281fe31aad383d0fa462384bebe55e98c6f59))
* **jit:** add shared SoA LIR, linear-scan splitting, stackmaps & ABI verifier (Wave 3B-LIR) ([#122](https://github.com/spiritledsoftware/aorta/issues/122)) ([540c530](https://github.com/spiritledsoftware/aorta/commit/540c530a7dff3b801427e61b6782eb288e539076))
* **jit:** add thin ARM64 LIR emitter targeting split CodeBuf (Wave 3B-Emit-ARM64) ([#141](https://github.com/spiritledsoftware/aorta/issues/141)) ([6b881f1](https://github.com/spiritledsoftware/aorta/commit/6b881f112301c4d2938877b2393cb3e490c6ef88))
* **jit:** add thin x86_64 SysV/Win64 LIR emitter targeting split CodeBuf (Wave 3B-Emit-X64) ([#135](https://github.com/spiritledsoftware/aorta/issues/135)) ([51bd0f3](https://github.com/spiritledsoftware/aorta/commit/51bd0f3f0b8ab97f6823f4857ee3bf40240f9457))
* **jit:** cut over Tier-2 to SoA SSA/LIR, add Per-Fn Code GC & delete legacy jit_opt (Wave 3B-Cutover) ([#147](https://github.com/spiritledsoftware/aorta/issues/147)) ([cd90c46](https://github.com/spiritledsoftware/aorta/commit/cd90c461dbe8fee1cc1bd8c632f86a63614ec2bd))


### Bug Fixes

* **builtins,vm:** enforce Map/Set receivers, Float16Array, String.normalize, and ShadowRealm isolation ([#144](https://github.com/spiritledsoftware/aorta/issues/144)) ([57cedab](https://github.com/spiritledsoftware/aorta/commit/57cedabd85a861e9f93ccf3d86153e8600dd97ab))
* **crypto,tls:** remove CSPRNG fallbacks, key clamping, cipher substitution, and BER/zeroization bugs ([#136](https://github.com/spiritledsoftware/aorta/issues/136)) ([0742fe1](https://github.com/spiritledsoftware/aorta/commit/0742fe1866b568035d58e6883e1e5bfef3c5cf85))
* **http,net:** resolve high-severity node_net_http and node_net_crypto bugs ([#138](https://github.com/spiritledsoftware/aorta/issues/138)) ([26651aa](https://github.com/spiritledsoftware/aorta/commit/26651aa5c5398b1052471d0a3f84675a06addfab))
* **jit,vm:** fix Tier-2 upvalue WB clobber (rw01 GC) & recover Wave 2 hot-path perf (Wave 2D) ([#116](https://github.com/spiritledsoftware/aorta/issues/116)) ([8c87c10](https://github.com/spiritledsoftware/aorta/commit/8c87c106ef14d31ef1abe15c0fb55cd071dbf4d1))
* **jit,vm:** Round 7 PR 7 — Baseline Deopt BB-Cache, Plain Array-Index Mega-Cache & Shape Bounds (512/512 V8 Core) ([#93](https://github.com/spiritledsoftware/aorta/issues/93)) ([64bbff1](https://github.com/spiritledsoftware/aorta/commit/64bbff1c3cad9143cd21f90dc2657991392f781b))
* **jit:** two-phase AI fixpoint and indirect-operand LICM/GVN checks in T3Deep SSA (Wave 3A-Fix) ([#139](https://github.com/spiritledsoftware/aorta/issues/139)) ([7974704](https://github.com/spiritledsoftware/aorta/commit/7974704f663a74b58ab0634384439436e1e7b19b))
* **node:** resolve high-severity bugs across fs, stream, zlib, cp, and core ([#142](https://github.com/spiritledsoftware/aorta/issues/142)) ([cf9e20e](https://github.com/spiritledsoftware/aorta/commit/cf9e20ea1346f8a7b5b3bd19050a04f5028c6834))
* **pm:** resolve security, durability, and Windows path bugs ([#140](https://github.com/spiritledsoftware/aorta/issues/140)) ([73e075e](https://github.com/spiritledsoftware/aorta/commit/73e075e5048a6fb572d39ff69d2ce1d469ae4221))
* **vm,jit,wasm,regexp,json,ts:** resolve 10 high-severity correctness bugs ([#137](https://github.com/spiritledsoftware/aorta/issues/137)) ([f930aac](https://github.com/spiritledsoftware/aorta/commit/f930aac928e6a1fb5eb716e051d31dd1c7524bf1))
* **vm,jit:** Round 7 PR 8 — Sync uv_nursery_free_len & call_poly_len across lean slow-op fast exit ([#94](https://github.com/spiritledsoftware/aorta/issues/94)) ([3e80fd7](https://github.com/spiritledsoftware/aorta/commit/3e80fd78977a53ba5e14056873adae753f2408cd))


### Performance

* **gc,jit:** Round 8 PR 1 — Flat byte card tables & minor-GC O(old) fixes ([#95](https://github.com/spiritledsoftware/aorta/issues/95)) ([83fd825](https://github.com/spiritledsoftware/aorta/commit/83fd8255a2178970b3ebb6ce2654542e8fbad670))
* **gc,jit:** Round 8 PR 2 — Copying bf_nursery & str_nursery + multi-age tenuring ([#96](https://github.com/spiritledsoftware/aorta/issues/96)) ([27b02cf](https://github.com/spiritledsoftware/aorta/commit/27b02cfa0964b17b0d26410dcc7db5dfaaca99c2))
* **gc,jit:** Round 8 PR 3 — Immix block-bump ObjCell nursery, mark_bitmap & epoch marks ([#97](https://github.com/spiritledsoftware/aorta/issues/97)) ([d4c58e8](https://github.com/spiritledsoftware/aorta/commit/d4c58e8be148de60ef91477bb88039ac9934c1f2))
* **gc,jit:** Wave 0 GC/nursery/tiny-span recovery & adaptive bf cap (R9 PR 1) ([#104](https://github.com/spiritledsoftware/aorta/issues/104)) ([59fa138](https://github.com/spiritledsoftware/aorta/commit/59fa138f978ab39f1f20181351851cc8867b3a8c))
* **gc,vm:** Round 8 PR 5 — Heap verifier (--gc-verify), root hardening & GC pacing tuning ([#99](https://github.com/spiritledsoftware/aorta/issues/99)) ([4c06a78](https://github.com/spiritledsoftware/aorta/commit/4c06a7804aa09a5fd2165e63c46f36827d8ab542))
* **gc:** Round 5 PR 4 — Minor-GC Sweep Fast Path, 8B ObjHot Stale Mark & Pow2 Arena Sizing ([#74](https://github.com/spiritledsoftware/aorta/issues/74)) ([7933c0a](https://github.com/spiritledsoftware/aorta/commit/7933c0a4a424aa6f73007676039ec7dde4b0226d))
* **gc:** Round 8 PR 4 — Card-backed incremental old-gen marking & sliced sweeping ([#98](https://github.com/spiritledsoftware/aorta/issues/98)) ([2865f6c](https://github.com/spiritledsoftware/aorta/commit/2865f6c466a85ff18c9fbfc2f5ef2b0e4ed744df))
* **heap,gc:** Round 6 PR B — 48B Shape compaction, bf_chunk release/trim_heap & DataView/weak GC fixes ([#80](https://github.com/spiritledsoftware/aorta/issues/80)) ([231289d](https://github.com/spiritledsoftware/aorta/commit/231289d719cae297745672abeaac621b6371f336))
* **heap,jit:** Round 6 PR D — True JSC overflow-only ObjButterfly (s0..s3 permanently inline) ([#82](https://github.com/spiritledsoftware/aorta/issues/82)) ([f2f973e](https://github.com/spiritledsoftware/aorta/commit/f2f973e913225070e1bb0d2363f646986d10b0f1))
* **heap,jit:** Round 6 PR E1 — JIT bf_free_lists reuse, 10-class slabs & GC/compile RSS relief ([#83](https://github.com/spiritledsoftware/aorta/issues/83)) ([841892c](https://github.com/spiritledsoftware/aorta/commit/841892c0969a20e706a1322de9a0586dfbdcc394))
* **heap,string:** Round 6 PR E2 — 48B JsString + str_chunks arena, 20B ClosureData inline upvals & compact Map/Set ([#84](https://github.com/spiritledsoftware/aorta/issues/84)) ([84c873c](https://github.com/spiritledsoftware/aorta/commit/84c873c888339a519b81113f08518855c51b2ba1))
* **heap:** Round 6 PR A2 — Unified 64B ObjCell, chunked-slab ObjButterfly & linear arena growth ([#79](https://github.com/spiritledsoftware/aorta/issues/79)) ([cb4ff83](https://github.com/spiritledsoftware/aorta/commit/cb4ff839c806e99e5d1b2d178cc1a0dffa8142a0))
* **jit-opt:** inline closed-upval WB and Arguments/Plain[i32] in OPT_LOAD_ELEM_DENSE ([#69](https://github.com/spiritledsoftware/aorta/issues/69)) ([1e25b7e](https://github.com/spiritledsoftware/aorta/commit/1e25b7eee8c8cb7ddab8d5de5e0df10cb53d5dbe))
* **jit-opt:** Round 4 PR 5B — Tier-2 inline STORE_PROP/GET_GLOBAL, real LICM & unboxed loop phis ([#66](https://github.com/spiritledsoftware/aorta/issues/66)) ([45e08ba](https://github.com/spiritledsoftware/aorta/commit/45e08bacd552be943f379dbd054693445c6e1061))
* **jit-opt:** Round 5 PR 1 — Tier-2 RegAlloc, Constant Remat, OOL Caller-Save, Poly4 ICs & Leaf Intrinsics ([#73](https://github.com/spiritledsoftware/aorta/issues/73)) ([08b27b2](https://github.com/spiritledsoftware/aorta/commit/08b27b2b621587b0f5c121640dc7b83002cd6560))
* **jit-opt:** Round 5 PR 6 — Tier-2 Dirty-Vreg Flush Elision, Deep Inlining Unlock & Inline Mega-Cache Probe ([#76](https://github.com/spiritledsoftware/aorta/issues/76)) ([2fbc1f6](https://github.com/spiritledsoftware/aorta/commit/2fbc1f67a824a7150a2b16ad338fd6495e32156f))
* **jit,heap:** Round 6 PR C — Direct ObjCell JIT/C-ABI cutover & complete ObjHot/bl_obj_sync extinction ([#81](https://github.com/spiritledsoftware/aorta/issues/81)) ([033d831](https://github.com/spiritledsoftware/aorta/commit/033d83194c6c7671e8481b84744841a036646777))
* **jit,vm:** Round 4 PR 6 — Async ZCT, Inline Proto-Getter IC, Gen/Getter JIT Routing & Lean Slow-Op Resume ([#68](https://github.com/spiritledsoftware/aorta/issues/68)) ([e1359f9](https://github.com/spiritledsoftware/aorta/commit/e1359f9c668a5daf034f55883416fd35bc95fcdd))
* **jit,vm:** Round 5 PR 5 — Fast Async/Await, Proto-Getter IC, Parent-Upval Closures, Tier-2 Warmup & Arguments Pool Reuse ([#77](https://github.com/spiritledsoftware/aorta/issues/77)) ([0097749](https://github.com/spiritledsoftware/aorta/commit/0097749fdf5a0dae8f53f4bef59c61abac058f5b))
* **jit,vm:** Round 7 PR 1 — CallPoly4, Accessor PICs, OSR Base & Runtime Yield Killers ([#86](https://github.com/spiritledsoftware/aorta/issues/86)) ([b3b0437](https://github.com/spiritledsoftware/aorta/commit/b3b04376db72dc8f3200212bd6a37c5fb9950682))
* **jit,vm:** Round 7 PR 5 — True Tier-2 Loop OSR & Allocation Sinking v2 ([#90](https://github.com/spiritledsoftware/aorta/issues/90)) ([8c4cac9](https://github.com/spiritledsoftware/aorta/commit/8c4cac93f3475b066c6a35a9e3a409d7a0e2634f))
* **jit:** eliminate slow-op stack walks, inline D6 boxes & optimize Tier-2 native hot paths (Wave 1E) ([#110](https://github.com/spiritledsoftware/aorta/issues/110)) ([cc4b33c](https://github.com/spiritledsoftware/aorta/commit/cc4b33c171f0e538c8b94cbc4f21077b2ae180ff))
* **jit:** port Baseline JIT to native CallFrames with inline CallIC & dual arity (Wave 1C) ([#107](https://github.com/spiritledsoftware/aorta/issues/107)) ([c64673a](https://github.com/spiritledsoftware/aorta/commit/c64673ad226ce2ad740ec8d5fca7682ca328cfb6))
* **jit:** port Tier-2 to native CallFrames, add Multi-Frame OSR Exit & cut over (Wave 1D) ([#109](https://github.com/spiritledsoftware/aorta/issues/109)) ([8b60fbf](https://github.com/spiritledsoftware/aorta/commit/8b60fbfc35db0d46b4ed7d90e91633c9ddf11c04))
* **jit:** Round 4 PR 3 — Top-4 Yield Cliff C-ABI Fast Paths ([#65](https://github.com/spiritledsoftware/aorta/issues/65)) ([978077e](https://github.com/spiritledsoftware/aorta/commit/978077e39fc85094661e79031d327f237962886f))
* **jit:** Round 4 PR 4 — C-ABI Native Builtin Fast Paths ([#70](https://github.com/spiritledsoftware/aorta/issues/70)) ([fd7a2ec](https://github.com/spiritledsoftware/aorta/commit/fd7a2ecf4c72e4d6a9700d75f0e4693f22ce546e))
* **jit:** Round 4 PR 5A — Tier-2 Deopt Elimination (51.9% → 9.9% on rw01_tsc) ([#63](https://github.com/spiritledsoftware/aorta/issues/63)) ([eab4c1f](https://github.com/spiritledsoftware/aorta/commit/eab4c1f791e8d858e5d995bab3936358dfc5f897))
* **jit:** Round 5 PR 3 — Leaf-Only C-ABI Native Dispatch, String-Nursery OP_ADD & Array.slice Fast Path ([#75](https://github.com/spiritledsoftware/aorta/issues/75)) ([8d13b2e](https://github.com/spiritledsoftware/aorta/commit/8d13b2e8ec5eee0aa4a0fd2f533eb5f733997741))
* **jit:** Round 7 PR 2 — Dom-Tree GVN/Guards, 6-Bit Clobbers & Tier-2 Str/Map/Set/Arr Intrinsics ([#85](https://github.com/spiritledsoftware/aorta/issues/85)) ([514d248](https://github.com/spiritledsoftware/aorta/commit/514d2480adcb8304eb4d5891b48b18a5c53f128e))
* **jit:** Round 7 PR 3 — Poly4, Accessor & Closure Inlining + has_closures Unlock ([#87](https://github.com/spiritledsoftware/aorta/issues/87)) ([08fa941](https://github.com/spiritledsoftware/aorta/commit/08fa9412ebdd50f399c60606a54af9b5f4204564))
* **jit:** Round 7 PR 6 — RegAlloc v2, Splitting, Coalescing, OID/F64 Codegen & Dataflow Flushes ([#91](https://github.com/spiritledsoftware/aorta/issues/91)) ([989aa38](https://github.com/spiritledsoftware/aorta/commit/989aa38e879f48069ec7693e6e7ef076d474681c))
* **jit:** stabilize Tier-2 deopts, add side exit_mask & drop LLInt (Wave 1A) ([#105](https://github.com/spiritledsoftware/aorta/issues/105)) ([226f789](https://github.com/spiritledsoftware/aorta/commit/226f789ffa1bfec82094690d88d15e6938698214))
* **release:** enable two-stage ThinLTO + PGO builds and flush .profraw on process.exit() ([#108](https://github.com/spiritledsoftware/aorta/issues/108)) ([e84461f](https://github.com/spiritledsoftware/aorta/commit/e84461fee806bf9c1cd9cafa11f9fd3c323b1f24))
* **vm,jit:** Round 7 PR 4 — Accessor/Closure Snapshots, Hono Async/ESM & P3b/P5a VM Infra ([#88](https://github.com/spiritledsoftware/aorta/issues/88)) ([dd447fd](https://github.com/spiritledsoftware/aorta/commit/dd447fde56ceeb49d9014b80fd55632b0bac69fb))
* **vm:** Round 5 PR 2 — Eliminate Prettier Interpreter Leaks & Lean Slow-Op Resume ([#71](https://github.com/spiritledsoftware/aorta/issues/71)) ([15cb2e1](https://github.com/spiritledsoftware/aorta/commit/15cb2e15621da8acf57539fd5be895e957893344))
* **web,jit,vm:** cut over native Web HTTP ObjKinds, add TypedArrayHot Baseline JIT & batch microtasks (Wave 3E-1b) ([#123](https://github.com/spiritledsoftware/aorta/issues/123)) ([af36016](https://github.com/spiritledsoftware/aorta/commit/af36016def5b119ae779f6a124b44f20b937d863))
* **web,string,json,builtins:** add native Web HTTP arena, SIMD strings, zero-copy JSON.parse, fast Array.sort & [@cold](https://github.com/cold) splits (Wave 3E-1a) ([#117](https://github.com/spiritledsoftware/aorta/issues/117)) ([adde934](https://github.com/spiritledsoftware/aorta/commit/adde9345a0517241bcf41692b7a6ca167fefebcd))


### Documentation

* **agents:** replace strict remote-offload rule with load-aware offrig guidance ([#103](https://github.com/spiritledsoftware/aorta/issues/103)) ([f908efe](https://github.com/spiritledsoftware/aorta/commit/f908efee1f8f4a7288914550e4f2484be8ec8cba))
* fix factual drift across repository and site docs ([#120](https://github.com/spiritledsoftware/aorta/issues/120)) ([86963b0](https://github.com/spiritledsoftware/aorta/commit/86963b0f432d4845551831da81eed5b53f42b8c4))
* tighten AGENTS.md and disclose module layout and release build ([#148](https://github.com/spiritledsoftware/aorta/issues/148)) ([da57045](https://github.com/spiritledsoftware/aorta/commit/da5704582b66be55d121b00fce21146ab69b25f1))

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
