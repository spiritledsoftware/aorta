# Contributing to Aorta

Thanks for helping. Aorta is early, so bug reports are as valuable as code. By taking part you agree to
the [Code of Conduct](CODE_OF_CONDUCT.md).

## Reporting bugs and asking for features

Open a [GitHub issue](https://github.com/spiritledsoftware/aorta/issues/new/choose) with the bug report or feature
request form. For a bug, include the commit or version you built, your OS and architecture, a minimal reproducer, and
whether the issue also reproduces with `--no-jit`. Report security problems privately instead, as
[SECURITY.md](SECURITY.md) says.

## Before you write code

For anything bigger than a small fix, open an issue first, or comment on one, so we can agree on the approach before
you spend time on it.

## Setting up

You need:

- [Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.28) `v0.0.28`
- `clang` and `lld` (for linking and compiling `csrc/jit_mem.c` and `csrc/proc_exit.c`)
- macOS (Apple Silicon arm64 for native ARM64 JIT tests), Linux (`x86_64`, `arm64`), or Windows (`x86_64` with MSVC + LLVM, as in CI)

```sh
# Type-check the codebase
BLOOD_CC=clang BLOOD_CPU=generic blood check

# Build the native binary
BLOOD_CPU=native blood build --opt 3 --lto thin -o target/aorta

# Run a targeted pure-Blood unit test file
blood test src/parser_tests.blood

# Run the full pure-Blood unit test suite
blood test
```

If you use [offrig](https://github.com/spiritledsoftware/offrig), `offrig.toml` is configured to offload heavy builds
and test suites onto remote Linux sandboxes.

Read [AGENTS.md](AGENTS.md) for Blood `v0.0.28` syntax conventions and build rules, [docs/agents/module-layout.md](docs/agents/module-layout.md) for module layout, and [docs/agents/release-build.md](docs/agents/release-build.md) for the release build recipe.

## Making a change

- Keep a pull request to one change, with tests for what it fixes or adds.
- Run `blood check` and targeted `blood test` runs for the files you touched before pushing.
- Update `README.md` when changing user-facing behavior or CLI flags.
- Title the pull request as a [Conventional Commit](https://www.conventionalcommits.org): `feat: ...` for user-visible
  additions, `fix: ...` for bug fixes, or `docs:`, `perf:`, `revert:`, `refactor:`, `test:`, `build:`, `ci:`, `chore:`,
  `style:`. A scope is optional (`fix(jit): ...`), and `!` after the type (`feat!: ...`) marks a breaking change. Pull
  requests are squashed on merge, so the PR title becomes the commit subject on `main`, and the
  `Conventional Commit title` check enforces this format.

AI-assisted contributions are welcome; `aorta` itself is built that way. You are responsible for what you submit:
read it, test it, and be ready to explain it.

## License

`aorta` is [MIT licensed](LICENSE). Contributions are accepted under the same license.
