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
    archiveExt: "tar.gz",
    binName: "aorta",
  },
  {
    triple: "x86_64-unknown-linux-gnu",
    dirName: "aorta-linux-x64",
    pkgName: "@spiritledsoftware/aorta-linux-x64",
    os: "linux",
    cpu: "x64",
    archiveExt: "tar.gz",
    binName: "aorta",
  },
  {
    triple: "aarch64-unknown-linux-gnu",
    dirName: "aorta-linux-arm64",
    pkgName: "@spiritledsoftware/aorta-linux-arm64",
    os: "linux",
    cpu: "arm64",
    archiveExt: "tar.gz",
    binName: "aorta",
  },
  {
    triple: "x86_64-pc-windows-msvc",
    dirName: "aorta-win32-x64",
    pkgName: "@spiritledsoftware/aorta-win32-x64",
    os: "win32",
    cpu: "x64",
    archiveExt: "zip",
    binName: "aorta.exe",
  },
];

function createDummyArchive(distDir, target) {
  const pkgDirName = `aorta-v${VERSION}-${target.triple}`;
  const stageRoot = join(distDir, `_build_${target.triple}`);
  const binDir = join(stageRoot, pkgDirName, "bin");
  mkdirSync(binDir, { recursive: true });

  const scriptPath = join(binDir, target.binName);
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

  const archivePath = join(distDir, `${pkgDirName}.${target.archiveExt}`);
  if (target.archiveExt === "tar.gz") {
    execFileSync("tar", ["-czf", archivePath, "-C", stageRoot, pkgDirName], {
      stdio: "inherit",
      env: { ...process.env, COPYFILE_DISABLE: "1" },
    });
  } else {
    execFileSync(
      "python3",
      [
        "-c",
        `
import os, sys, zipfile
archive_path, stage_root, pkg_dir = sys.argv[1:4]
with zipfile.ZipFile(archive_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
    for root, _, files in os.walk(os.path.join(stage_root, pkg_dir)):
        for name in files:
            full = os.path.join(root, name)
            rel = os.path.relpath(full, stage_root)
            zf.write(full, rel)
`,
        archivePath,
        stageRoot,
        pkgDirName,
      ],
      { stdio: "inherit" }
    );
  }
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
  const partialOutDir = join(workDir, "out-partial");
  const outDir = join(workDir, "out");
  const npmCacheDir = join(workDir, "npm-cache");
  mkdirSync(distDir, { recursive: true });
  mkdirSync(npmCacheDir, { recursive: true });

  try {
    // 1. Missing archives must fail cleanly by default.
    const missingRes = spawnSync(
      process.execPath,
      [STAGE_SCRIPT, "--version", VERSION, "--dist", distDir, "--out", outDir],
      { encoding: "utf8" }
    );
    assert.notEqual(missingRes.status, 0, "stage-npm should fail when archives are missing");
    assert.match(missingRes.stderr, /Missing release archive/);

    // 2. Create the 3 Unix tarballs first and verify:
    //    - strict default rejects missing Windows zip
    //    - --allow-missing-targets stages the 3 Unix targets + main package
    for (const target of TARGETS.filter((t) => t.archiveExt === "tar.gz")) {
      createDummyArchive(distDir, target);
    }

    const missingWinRes = spawnSync(
      process.execPath,
      [STAGE_SCRIPT, "--version", VERSION, "--dist", distDir, "--out", outDir],
      { encoding: "utf8" }
    );
    assert.notEqual(missingWinRes.status, 0, "default stage-npm must require Windows zip");
    assert.match(missingWinRes.stderr, /x86_64-pc-windows-msvc\.zip/);

    execFileSync(
      process.execPath,
      [
        STAGE_SCRIPT,
        "--version",
        VERSION,
        "--dist",
        distDir,
        "--out",
        partialOutDir,
        "--allow-missing-targets",
      ],
      { stdio: "inherit" }
    );
    assert.ok(existsSync(join(partialOutDir, "aorta", "package.json")));
    assert.ok(!existsSync(join(partialOutDir, "aorta-win32-x64")));

    // 3. Add the Windows zip and run full strict staging for all 5 packages.
    for (const target of TARGETS.filter((t) => t.archiveExt === "zip")) {
      createDummyArchive(distDir, target);
    }

    execFileSync(
      process.execPath,
      [STAGE_SCRIPT, "--version", `v${VERSION}`, "--dist", distDir, "--out", outDir],
      { stdio: "inherit" }
    );

    // 4. Validate all 5 staged package.json files and binary files.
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
      assert.ok((statSync(join(pkgDir, "bin", target.binName)).mode & 0o111) !== 0);
    }

    // 5. Run `npm pack --dry-run` on all 5 staged packages.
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

    // 6. Simulate an installed node_modules layout and execute bin/aorta.js.
    const installRoot = join(workDir, "installed");
    const scopeDir = join(installRoot, "node_modules", "@spiritledsoftware");
    mkdirSync(scopeDir, { recursive: true });
    cpSync(join(outDir, "aorta"), join(scopeDir, "aorta"), { recursive: true });
    for (const target of TARGETS) {
      cpSync(join(outDir, target.dirName), join(scopeDir, target.dirName), { recursive: true });
    }

    const shimPath = join(scopeDir, "aorta", "bin", "aorta.js");

    // 6a. Direct execution on the real host platform if supported.
    const hostTarget = TARGETS.find((t) => t.os === process.platform && t.cpu === process.arch);
    if (hostTarget) {
      const direct = spawnSync(process.execPath, [shimPath, "--version", "hello"], {
        encoding: "utf8",
      });
      assert.equal(direct.status, 0, `direct shim failed: ${direct.stderr}`);
      assert.equal(direct.stdout.trim(), `mock-aorta:${hostTarget.triple}:--version hello`);
    }

    // 6b. Arg forwarding across all 4 supported platforms (including win32/x64!).
    for (const target of TARGETS) {
      const res = runWithPlatformOverride(shimPath, ["-e", "console.log(4)"], {
        platform: target.os,
        arch: target.cpu,
      });
      assert.equal(res.status, 0, `shim failed for ${target.os}/${target.cpu}: ${res.stderr}`);
      assert.equal(res.stdout.trim(), `mock-aorta:${target.triple}:-e console.log(4)`);
    }

    // 6c. Non-zero exit code forwarding.
    const exitRes = runWithPlatformOverride(shimPath, ["--exit-code", "42"], {
      platform: "linux",
      arch: "x64",
    });
    assert.equal(exitRes.status, 42);

    // 6d. AORTA_BINARY_PATH override works regardless of platform.
    const customBin = join(scopeDir, "aorta-linux-x64", "bin", "aorta");
    const overrideRes = runWithPlatformOverride(shimPath, ["--custom"], {
      platform: "freebsd",
      arch: "x64",
      env: { AORTA_BINARY_PATH: customBin },
    });
    assert.equal(overrideRes.status, 0, `AORTA_BINARY_PATH failed: ${overrideRes.stderr}`);
    assert.equal(overrideRes.stdout.trim(), "mock-aorta:x86_64-unknown-linux-gnu:--custom");

    // 6e. Unsupported platform: Intel macOS (darwin/x64).
    const macIntelRes = runWithPlatformOverride(shimPath, ["--version"], {
      platform: "darwin",
      arch: "x64",
      env: { AORTA_BINARY_PATH: "" },
    });
    assert.notEqual(macIntelRes.status, 0);
    assert.match(macIntelRes.stderr, /Apple Silicon \(arm64\)/);
    assert.match(macIntelRes.stderr, /Blood v0\.0\.23/);
    assert.match(macIntelRes.stderr, /https:\/\/aorta\.spiritledsoftware\.com\/docs\/getting-started\//);

    // 6f. Unsupported platform: Windows arm64 (win32/arm64).
    const winArmRes = runWithPlatformOverride(shimPath, ["--version"], {
      platform: "win32",
      arch: "arm64",
      env: { AORTA_BINARY_PATH: "" },
    });
    assert.notEqual(winArmRes.status, 0);
    assert.match(winArmRes.stderr, /unsupported platform "win32\/arm64"/);
    assert.match(winArmRes.stderr, /win32-x64/);

    // 6g. Missing optional platform package (--no-optional scenario).
    const noOptRoot = join(workDir, "no-optional");
    const noOptScope = join(noOptRoot, "node_modules", "@spiritledsoftware");
    mkdirSync(noOptScope, { recursive: true });
    cpSync(join(outDir, "aorta"), join(noOptScope, "aorta"), { recursive: true });
    const noOptRes = runWithPlatformOverride(
      join(noOptScope, "aorta", "bin", "aorta.js"),
      ["--version"],
      { platform: "win32", arch: "x64", env: { AORTA_BINARY_PATH: "" } }
    );
    assert.notEqual(noOptRes.status, 0);
    assert.match(noOptRes.stderr, /optional dependencies/i);
    assert.match(noOptRes.stderr, /@spiritledsoftware\/aorta-win32-x64/);

    process.stdout.write("test-npm: all checks passed (5 packages)\n");
  } finally {
    rmSync(workDir, { recursive: true, force: true });
  }
}

main();
