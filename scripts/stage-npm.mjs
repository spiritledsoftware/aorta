#!/usr/bin/env node
import { execFileSync } from "node:child_process";
import {
  chmodSync,
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(__dirname, "..");

const TARGETS = [
  {
    triple: "aarch64-apple-darwin",
    dirName: "aorta-darwin-arm64",
    pkgName: "@spiritledsoftware/aorta-darwin-arm64",
    os: ["darwin"],
    cpu: ["arm64"],
    label: "macOS (Apple Silicon / arm64)",
  },
  {
    triple: "x86_64-unknown-linux-gnu",
    dirName: "aorta-linux-x64",
    pkgName: "@spiritledsoftware/aorta-linux-x64",
    os: ["linux"],
    cpu: ["x64"],
    label: "Linux (x86_64)",
  },
  {
    triple: "aarch64-unknown-linux-gnu",
    dirName: "aorta-linux-arm64",
    pkgName: "@spiritledsoftware/aorta-linux-arm64",
    os: ["linux"],
    cpu: ["arm64"],
    label: "Linux (arm64 / aarch64)",
  },
];

function usage() {
  process.stderr.write(
    "Usage: node scripts/stage-npm.mjs --version <ver> --dist <tarballs-dir> --out <staging-dir>\n"
  );
}

function parseArgs(argv) {
  const opts = { version: "", dist: "", out: "" };
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    if (arg === "-h" || arg === "--help") {
      usage();
      process.exit(0);
    } else if (arg === "--version" && i + 1 < argv.length) {
      opts.version = argv[++i];
    } else if (arg.startsWith("--version=")) {
      opts.version = arg.slice("--version=".length);
    } else if (arg === "--dist" && i + 1 < argv.length) {
      opts.dist = argv[++i];
    } else if (arg.startsWith("--dist=")) {
      opts.dist = arg.slice("--dist=".length);
    } else if (arg === "--out" && i + 1 < argv.length) {
      opts.out = argv[++i];
    } else if (arg.startsWith("--out=")) {
      opts.out = arg.slice("--out=".length);
    } else {
      throw new Error(`Unknown argument: ${arg}`);
    }
  }

  const version = opts.version.replace(/^v/, "");
  if (!version) {
    throw new Error("--version is required");
  }
  if (!opts.dist) {
    throw new Error("--dist is required");
  }
  if (!opts.out) {
    throw new Error("--out is required");
  }
  return {
    version,
    distDir: resolve(opts.dist),
    outDir: resolve(opts.out),
  };
}

function main() {
  const { version, distDir, outDir } = parseArgs(process.argv.slice(2));
  const licensePath = join(REPO_ROOT, "LICENSE");
  const mainPkgSrcDir = join(REPO_ROOT, "npm", "aorta");
  const mainPkgJsonPath = join(mainPkgSrcDir, "package.json");
  const mainBinSrcPath = join(mainPkgSrcDir, "bin", "aorta.js");
  const mainReadmeSrcPath = join(mainPkgSrcDir, "README.md");

  for (const requiredFile of [licensePath, mainPkgJsonPath, mainBinSrcPath, mainReadmeSrcPath]) {
    if (!existsSync(requiredFile)) {
      throw new Error(`Missing required repository file: ${requiredFile}`);
    }
  }

  // Verify all 3 release tarballs exist before staging anything so we never emit partial packages.
  const tarballs = TARGETS.map((target) => {
    const archiveBase = `aorta-v${version}-${target.triple}`;
    const tarballPath = join(distDir, `${archiveBase}.tar.gz`);
    if (!existsSync(tarballPath)) {
      throw new Error(`Missing release tarball: ${tarballPath}`);
    }
    return { target, archiveBase, tarballPath };
  });

  mkdirSync(outDir, { recursive: true });
  const extractTmp = mkdtempSync(join(tmpdir(), "aorta-stage-npm-"));

  try {
    const mainTemplate = JSON.parse(readFileSync(mainPkgJsonPath, "utf8"));

    for (const { target, archiveBase, tarballPath } of tarballs) {
      const targetExtractDir = join(extractTmp, target.dirName);
      mkdirSync(targetExtractDir, { recursive: true });
      execFileSync("tar", ["-xzf", tarballPath, "-C", targetExtractDir], { stdio: "inherit" });

      const extractedBin = join(targetExtractDir, archiveBase, "bin", "aorta");
      if (!existsSync(extractedBin)) {
        throw new Error(`Tarball ${tarballPath} does not contain ${archiveBase}/bin/aorta`);
      }

      const pkgOutDir = join(outDir, target.dirName);
      rmSync(pkgOutDir, { recursive: true, force: true });
      mkdirSync(join(pkgOutDir, "bin"), { recursive: true });

      const stagedBin = join(pkgOutDir, "bin", "aorta");
      copyFileSync(extractedBin, stagedBin);
      chmodSync(stagedBin, 0o755);
      copyFileSync(licensePath, join(pkgOutDir, "LICENSE"));

      const platformPkg = {
        name: target.pkgName,
        version,
        description: `Prebuilt Aorta binary for ${target.label}`,
        os: target.os,
        cpu: target.cpu,
        files: ["bin", "LICENSE"],
        license: mainTemplate.license || "MIT",
        repository: {
          type: "git",
          url: "git+https://github.com/spiritledsoftware/aorta.git",
        },
        homepage: mainTemplate.homepage || "https://aorta.spiritledsoftware.com",
        bugs: mainTemplate.bugs || { url: "https://github.com/spiritledsoftware/aorta/issues" },
        preferUnplugged: true,
        publishConfig: {
          access: "public",
        },
      };

      writeFileSync(join(pkgOutDir, "package.json"), `${JSON.stringify(platformPkg, null, 2)}\n`);
    }

    const mainOutDir = join(outDir, "aorta");
    rmSync(mainOutDir, { recursive: true, force: true });
    mkdirSync(join(mainOutDir, "bin"), { recursive: true });

    const optionalDependencies = {};
    for (const target of TARGETS) {
      optionalDependencies[target.pkgName] = version;
    }

    const stagedMainPkg = {
      ...mainTemplate,
      version,
      optionalDependencies,
    };

    writeFileSync(join(mainOutDir, "package.json"), `${JSON.stringify(stagedMainPkg, null, 2)}\n`);
    const stagedMainBin = join(mainOutDir, "bin", "aorta.js");
    copyFileSync(mainBinSrcPath, stagedMainBin);
    chmodSync(stagedMainBin, 0o755);
    copyFileSync(mainReadmeSrcPath, join(mainOutDir, "README.md"));
    copyFileSync(licensePath, join(mainOutDir, "LICENSE"));

    process.stdout.write(`Staged 4 npm packages for version ${version} into ${outDir}\n`);
  } finally {
    rmSync(extractTmp, { recursive: true, force: true });
  }
}

try {
  main();
} catch (err) {
  process.stderr.write(`stage-npm: ${err instanceof Error ? err.message : String(err)}\n`);
  process.exit(1);
}
