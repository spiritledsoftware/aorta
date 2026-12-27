#!/usr/bin/env node
"use strict";

const { spawnSync } = require("node:child_process");

const DOCS_URL = "https://aorta.spiritledsoftware.com/docs/getting-started/";

const PLATFORM_PACKAGES = {
  "darwin-arm64": { pkg: "@spiritledsoftware/aorta-darwin-arm64", bin: "bin/aorta" },
  "linux-x64": { pkg: "@spiritledsoftware/aorta-linux-x64", bin: "bin/aorta" },
  "linux-arm64": { pkg: "@spiritledsoftware/aorta-linux-arm64", bin: "bin/aorta" },
  "win32-x64": { pkg: "@spiritledsoftware/aorta-win32-x64", bin: "bin/aorta.exe" },
};

function fail(message) {
  process.stderr.write(`aorta: ${message}\n`);
  process.exit(1);
}

function resolveBinaryPath() {
  const override = process.env.AORTA_BINARY_PATH;
  if (override && override.trim() !== "") {
    return override;
  }

  const { platform, arch } = process;
  if (platform === "darwin" && arch === "x64") {
    fail(
      `prebuilt macOS binaries require Apple Silicon (arm64) because Blood v0.0.25 has no Intel macOS toolchain.\n` +
        `See ${DOCS_URL} for details.`
    );
  }

  const key = `${platform}-${arch}`;
  const entry = PLATFORM_PACKAGES[key];
  if (!entry) {
    const supported = Object.keys(PLATFORM_PACKAGES).join(", ");
    fail(
      `unsupported platform "${platform}/${arch}". Supported platforms: ${supported}.\n` +
        `See ${DOCS_URL} for build and platform details.`
    );
  }

  try {
    return require.resolve(`${entry.pkg}/${entry.bin}`);
  } catch (err) {
    if (err && err.code === "MODULE_NOT_FOUND") {
      fail(
        `platform binary package "${entry.pkg}" is not installed.\n` +
          `This usually happens if optional dependencies were skipped (e.g. --no-optional or --omit=optional).\n` +
          `Reinstall without skipping optional dependencies, install "${entry.pkg}" directly, set AORTA_BINARY_PATH, ` +
          `or use the curl/PowerShell/Homebrew installer at ${DOCS_URL}`
      );
    }
    throw err;
  }
}

const binPath = resolveBinaryPath();
const result = spawnSync(binPath, process.argv.slice(2), { stdio: "inherit" });

if (result.error) {
  fail(`failed to execute "${binPath}": ${result.error.message}`);
}

if (result.signal) {
  process.kill(process.pid, result.signal);
}

process.exit(result.status ?? 1);
