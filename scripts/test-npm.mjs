#!/usr/bin/env node
import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import {
  chmodSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  statSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(__dirname, "..");
const STAGE_SCRIPT = join(REPO_ROOT, "scripts", "stage-npm.mjs");

const VERSION = "0.1.0";
const TARGETS = [
  {
    triple: "aarch64-apple-darwin",
    dirName: "aorta-darwin-arm64",
    pkgName: "@spiritledsoftware/aorta-darwin-arm64",
    os: "darwin",
    cpu: "arm64",
  },
  {
    triple: "x86_64-unknown-linux-gnu",
    dirName: "aorta-linux-x64",
    pkgName: "@spiritledsoftware/aorta-linux-x64",
    os: "linux",
    cpu: "x64",
  },
  {
    triple: "aarch64-unknown-linux-gnu",
    dirName: "aorta-linux-arm64",
    pkgName: "@spiritledsoftware/aorta-linux-arm64",
    os: "linux",
    cpu: "arm64",
  },
];

function createDummyTarball(distDir, target) {
  const pkgDirName = `aorta-v${VERSION}-${target.triple}`;
  const stageRoot = join(distDir, `_build_${target.triple}`);
  const binDir = join(stageRoot, pkgDirName, "bin");
  mkdirSync(binDir, { recursive: true });

  const scriptPath = join(binDir, "aorta");
  writeFileSync(
    scriptPath,
    [
      "#!/bin/sh",
      "set -eu",
      'if [ "${1:-}" = "--exit-code" ]; then exit "${2:-1}"; fi',
      `printf 'mock-aorta:${target.triple}:%s\\n' "$*"`,
      "",
    ].join("\n")
  );
  chmodSync(scriptPath, 0o755);

  const tarballPath = join(distDir, `${pkgDirName}.tar.gz`);
  execFileSync("tar", ["-czf", tarballPath, "-C", stageRoot, pkgDirName], {
    stdio: "inherit",
    env: { ...process.env, COPYFILE_DISABLE: "1" },
  });
  rmSync(stageRoot, { recursive: true, force: true });
}

function runWithPlatformOverride(binPath, args, { platform, arch, env = {} }) {
  const preload = [
    `Object.defineProperty(process, "platform", { value: ${JSON.stringify(platform)} });`,
    `Object.defineProperty(process, "arch", { value: ${JSON.stringify(arch)} });`,
    `process.argv = [process.execPath, ${JSON.stringify(binPath)}, ...${JSON.stringify(args)}];`,
    `require(${JSON.stringify(binPath)});`,
  ].join("\n");

  return spawnSync(process.execPath, ["-e", preload], {
    encoding: "utf8",
    env: { ...process.env, ...env },
  });
}

function main() {
  const workDir = mkdtempSync(join(tmpdir(), "aorta-test-npm-"));
  const distDir = join(workDir, "dist");
  const outDir = join(workDir, "out");
  const npmCacheDir = join(workDir, "npm-cache");
  mkdirSync(distDir, { recursive: true });
  mkdirSync(npmCacheDir, { recursive: true });

  try {
    // 1. Missing tarballs must fail cleanly.
    const missingRes = spawnSync(
      process.execPath,
      [STAGE_SCRIPT, "--version", VERSION, "--dist", distDir, "--out", outDir],
      { encoding: "utf8" }
    );
    assert.notEqual(missingRes.status, 0, "stage-npm should fail when tarballs are missing");
    assert.match(missingRes.stderr, /Missing release tarball/);

    // 2. Create all 3 dummy tarballs and stage npm packages.
    for (const target of TARGETS) {
      createDummyTarball(distDir, target);
    }

    execFileSync(
      process.execPath,
      [STAGE_SCRIPT, "--version", `v${VERSION}`, "--dist", distDir, "--out", outDir],
      { stdio: "inherit" }
    );

    // 3. Validate all 4 staged package.json files and executable permissions.
    const mainPkg = JSON.parse(readFileSync(join(outDir, "aorta", "package.json"), "utf8"));
    assert.equal(mainPkg.name, "@spiritledsoftware/aorta");
    assert.equal(mainPkg.version, VERSION);
    assert.equal(mainPkg.bin.aorta, "bin/aorta.js");
    assert.equal(mainPkg.publishConfig.access, "public");
    assert.equal(mainPkg.license, "MIT");
    assert.ok(existsSync(join(outDir, "aorta", "LICENSE")));
    assert.ok(existsSync(join(outDir, "aorta", "README.md")));
    assert.ok((statSync(join(outDir, "aorta", "bin", "aorta.js")).mode & 0o111) !== 0);

    for (const target of TARGETS) {
      assert.equal(mainPkg.optionalDependencies[target.pkgName], VERSION);
      const pkgDir = join(outDir, target.dirName);
      const pkgJson = JSON.parse(readFileSync(join(pkgDir, "package.json"), "utf8"));
      assert.equal(pkgJson.name, target.pkgName);
      assert.equal(pkgJson.version, VERSION);
      assert.deepEqual(pkgJson.os, [target.os]);
      assert.deepEqual(pkgJson.cpu, [target.cpu]);
      assert.equal(pkgJson.publishConfig.access, "public");
      assert.equal(pkgJson.license, "MIT");
      assert.ok(existsSync(join(pkgDir, "LICENSE")));
      assert.ok((statSync(join(pkgDir, "bin", "aorta")).mode & 0o111) !== 0);
    }

    // 4. Run `npm pack --dry-run` on all 4 staged packages.
    const npmCmd = process.platform === "win32" ? "npm.cmd" : "npm";
    for (const dirName of ["aorta", ...TARGETS.map((t) => t.dirName)]) {
      const packRes = spawnSync(npmCmd, ["pack", "--dry-run"], {
        cwd: join(outDir, dirName),
        encoding: "utf8",
        env: { ...process.env, npm_config_cache: npmCacheDir },
      });
      assert.equal(
        packRes.status,
        0,
        `npm pack --dry-run failed for ${dirName}: ${packRes.stderr}`
      );
    }

    // 5. Simulate an installed node_modules layout and execute bin/aorta.js.
    const installRoot = join(workDir, "installed");
    const scopeDir = join(installRoot, "node_modules", "@spiritledsoftware");
    mkdirSync(scopeDir, { recursive: true });
    cpSync(join(outDir, "aorta"), join(scopeDir, "aorta"), { recursive: true });
    for (const target of TARGETS) {
      cpSync(join(outDir, target.dirName), join(scopeDir, target.dirName), { recursive: true });
    }

    const shimPath = join(scopeDir, "aorta", "bin", "aorta.js");

    // 5a. Direct execution on the real host platform if supported.
    const hostTarget = TARGETS.find((t) => t.os === process.platform && t.cpu === process.arch);
    if (hostTarget) {
      const direct = spawnSync(process.execPath, [shimPath, "--version", "hello"], {
        encoding: "utf8",
      });
      assert.equal(direct.status, 0, `direct shim failed: ${direct.stderr}`);
      assert.equal(direct.stdout.trim(), `mock-aorta:${hostTarget.triple}:--version hello`);
    }

    // 5b. Arg forwarding across all 3 supported platforms.
    for (const target of TARGETS) {
      const res = runWithPlatformOverride(shimPath, ["-e", "console.log(4)"], {
        platform: target.os,
        arch: target.cpu,
      });
      assert.equal(res.status, 0, `shim failed for ${target.os}/${target.cpu}: ${res.stderr}`);
      assert.equal(res.stdout.trim(), `mock-aorta:${target.triple}:-e console.log(4)`);
    }

    // 5c. Non-zero exit code forwarding.
    const exitRes = runWithPlatformOverride(shimPath, ["--exit-code", "42"], {
      platform: "linux",
      arch: "x64",
    });
    assert.equal(exitRes.status, 42);

    // 5d. AORTA_BINARY_PATH override works regardless of platform.
    const customBin = join(scopeDir, "aorta-linux-x64", "bin", "aorta");
    const overrideRes = runWithPlatformOverride(shimPath, ["--custom"], {
      platform: "win32",
      arch: "x64",
      env: { AORTA_BINARY_PATH: customBin },
    });
    assert.equal(overrideRes.status, 0, `AORTA_BINARY_PATH failed: ${overrideRes.stderr}`);
    assert.equal(overrideRes.stdout.trim(), "mock-aorta:x86_64-unknown-linux-gnu:--custom");

    // 5e. Unsupported platform: Intel macOS (darwin/x64).
    const macIntelRes = runWithPlatformOverride(shimPath, ["--version"], {
      platform: "darwin",
      arch: "x64",
      env: { AORTA_BINARY_PATH: "" },
    });
    assert.notEqual(macIntelRes.status, 0);
    assert.match(macIntelRes.stderr, /Apple Silicon \(arm64\)/);
    assert.match(macIntelRes.stderr, /Blood v0\.0\.23/);
    assert.match(macIntelRes.stderr, /https:\/\/aorta\.spiritledsoftware\.com\/docs\/getting-started\//);

    // 5f. Unsupported platform: Windows (win32/x64).
    const winRes = runWithPlatformOverride(shimPath, ["--version"], {
      platform: "win32",
      arch: "x64",
      env: { AORTA_BINARY_PATH: "" },
    });
    assert.notEqual(winRes.status, 0);
    assert.match(winRes.stderr, /unsupported platform "win32\/x64"/);
    assert.match(winRes.stderr, /darwin-arm64/);

    // 5g. Missing optional platform package (--no-optional scenario).
    const noOptRoot = join(workDir, "no-optional");
    const noOptScope = join(noOptRoot, "node_modules", "@spiritledsoftware");
    mkdirSync(noOptScope, { recursive: true });
    cpSync(join(outDir, "aorta"), join(noOptScope, "aorta"), { recursive: true });
    const noOptRes = runWithPlatformOverride(
      join(noOptScope, "aorta", "bin", "aorta.js"),
      ["--version"],
      { platform: "linux", arch: "x64", env: { AORTA_BINARY_PATH: "" } }
    );
    assert.notEqual(noOptRes.status, 0);
    assert.match(noOptRes.stderr, /optional dependencies/i);
    assert.match(noOptRes.stderr, /@spiritledsoftware\/aorta-linux-x64/);

    process.stdout.write("test-npm: all checks passed\n");
  } finally {
    rmSync(workDir, { recursive: true, force: true });
  }
}

main();
