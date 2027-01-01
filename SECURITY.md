# Security policy

## Reporting a vulnerability

Report it privately through GitHub's private vulnerability reporting:
[report a vulnerability](https://github.com/spiritledsoftware/aorta/security/advisories/new) (the repository's **Security**
tab, then **Report a vulnerability**). If you cannot use GitHub advisories, email
[social@spiritledsoftware.com](mailto:social@spiritledsoftware.com). Please don't open a public issue, pull request, or
discussion for a security issue.

Include what you can of:

- what the problem is, and what an attacker gains;
- the `aorta` commit or version and the OS/architecture (for example, macOS arm64 vs Linux x86_64);
- a minimal JavaScript, TypeScript, or WebAssembly reproducer;
- any relevant CLI flags (such as `--no-jit` or `--allow-natives-syntax`).

## What happens next

We read every report, reply on the advisory, and keep you posted while we confirm and fix it. Once a fix is released,
we publish the advisory and credit you if you wish. This is a small project: there is no bounty and no fixed response
time.

## Supported versions

Only the latest release gets fixes, and `main`. There are no release branches.

## Scope

`aorta` executes JavaScript, TypeScript, WebAssembly, and Node.js-compatible code natively, including ARM64 and
x86_64 JIT compilers and a pure-Blood TLS 1.3 / crypto implementation. These are in scope, among others:

- VM, bytecode compiler, GC, or JIT memory safety bugs (out-of-bounds reads/writes, use-after-free, type confusion);
- JIT executable memory / `MAP_JIT` W^X (`src/jit_os.blood`) violations or code-generation escapes;
- WebAssembly linear-memory or bounds-check bypasses;
- TLS 1.3 handshake, X.509 certificate verification, or cryptographic implementation flaws;
- crashes or memory corruption triggered by untrusted JavaScript input under default flags.

Running local Node.js APIs (`fs`, `child_process`, `net`, etc.) grants the executing script the host user's privileges by
design. `--allow-natives-syntax` is a testing/debugging flag intended only for trusted V8 test suites, not untrusted
code.
