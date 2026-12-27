# Changelog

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
