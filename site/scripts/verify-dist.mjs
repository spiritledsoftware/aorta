import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const siteDir = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const distDir = resolve(siteDir, "dist");
const PROD_URL = "https://aorta.spiritledsoftware.com";

for (const rel of [
  "index.html",
  "404.html",
  "docs/index.html",
  "docs/getting-started/index.html",
  "docs/cli-reference/index.html",
  "docs/node-and-web-apis/index.html",
  "docs/benchmarks/index.html",
  "docs/architecture/index.html",
  "llms.txt",
  "llms-full.txt",
  "install.sh",
  "install.ps1",
  "robots.txt",
  "sitemap-index.xml",
  "sitemap-0.xml",
  "favicon.svg",
  "apple-touch-icon.png",
  "og-image.png",
  "grain-tile.png",
  "fonts/anton.woff2",
  "fonts/openmono-kinky-400.woff2",
  "fonts/openmono-brand-700.woff2",
  "fonts/openmono-cond-500.woff2",
  "_headers",
  "_redirects",
]) {
  assert.ok(existsSync(resolve(distDir, rel)), `Missing built artifact: ${rel}`);
}

const indexHtml = readFileSync(resolve(distDir, "index.html"), "utf8");

assert.ok(
  indexHtml.includes(`<link rel="canonical" href="${PROD_URL}/"`) &&
    indexHtml.includes('<link rel="alternate" type="text/plain" title="llms.txt" href="/llms.txt"') &&
    indexHtml.includes(`content="${PROD_URL}/og-image.png"`) &&
    indexHtml.includes('name="twitter:card" content="summary_large_image"') &&
    indexHtml.includes('"@type":"SoftwareApplication"'),
  "Landing page missing canonical, llms.txt alternate, OG/Twitter image, or JSON-LD metadata",
);

assert.ok(
  indexHtml.includes('id="bs-ink"') && indexHtml.includes("BLOOD."),
  "Landing page must include the #bs-ink SVG displacement filter and BLOOD. display headline",
);

assert.ok(
  indexHtml.includes('id="tab-real-world"') &&
    indexHtml.includes('id="tab-bun-node"') &&
    indexHtml.includes('id="tab-ram-cpu"') &&
    indexHtml.includes('id="tab-jsc"') &&
    indexHtml.includes('id="tab-showcase"'),
  "Landing page must include Public OSS plus all four core benchmark tabs",
);

assert.ok(
  indexHtml.includes("5.67 ms") &&
    indexHtml.includes("31.3 ms") &&
    indexHtml.includes("60.2 ms") &&
    indexHtml.includes("4.9ms") &&
    indexHtml.includes("7.1x FASTER") &&
    indexHtml.includes("16 MB") &&
    indexHtml.includes("2.14x"),
  "Landing page must reflect verified direct-native v0.4.0 and Waves 20-22 benchmark numbers",
);

// Verify zero em-dashes, en-dashes, or spaced hyphens in visible landing page prose.
const proseOnly = indexHtml
  .replace(/<script[\s\S]*?<\/script>/gi, " ")
  .replace(/<style[\s\S]*?<\/style>/gi, " ")
  .replace(/<pre[\s\S]*?<\/pre>/gi, " ")
  .replace(/<svg[\s\S]*?<\/svg>/gi, " ")
  .replace(/<[^>]+>/g, " ")
  .replace(/&amp;/g, "&")
  .replace(/&lt;/g, "<")
  .replace(/&gt;/g, ">")
  .replace(/&quot;/g, '"')
  .replace(/\s+/g, " ");

assert.ok(!proseOnly.includes("—") && !proseOnly.includes("&mdash;"), "Landing page must not contain em-dashes");
assert.ok(!proseOnly.includes("–") && !proseOnly.includes("&ndash;"), "Landing page must not contain en-dashes");
assert.ok(!proseOnly.includes(" - "), "Landing page prose must not contain spaced hyphens");
assert.ok(!proseOnly.includes(";"), "Landing page prose must not contain semicolons");
assert.ok(!proseOnly.includes("!"), "Landing page prose must not contain exclamation marks");
assert.ok(!proseOnly.includes(".blood"), "Landing page prose must not expose internal .blood filenames");

// Verify flat-surface and explicit-transition rules across site/src/.
function walkFiles(dir, pattern, out = []) {
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const full = resolve(dir, entry.name);
    if (entry.isDirectory()) {
      walkFiles(full, pattern, out);
    } else if (pattern.test(entry.name)) {
      out.push(full);
    }
  }
  return out;
}

function stripCssAndHtmlComments(src) {
  return src.replace(/\/\*[\s\S]*?\*\//g, "").replace(/<!--[\s\S]*?-->/g, "");
}

for (const file of walkFiles(resolve(siteDir, "src"), /\.(css|astro)$/)) {
  const src = stripCssAndHtmlComments(readFileSync(file, "utf8"));
  assert.ok(
    !/(?<![-\w])box-shadow\s*:(?!\s*none\s*(?:!important\s*)?(?:;|}))/i.test(src),
    `Flat-surface rule violated: non-none box-shadow found in ${file}`,
  );
  assert.ok(
    !/(?<![-\w])backdrop-filter\s*:(?!\s*none\s*(?:!important\s*)?(?:;|}))/i.test(src),
    `Flat-surface rule violated: non-none backdrop-filter found in ${file}`,
  );
  assert.ok(
    !/(?<![-\w])transition\s*:\s*all\b/i.test(src),
    `Explicit-transition rule violated: transition: all found in ${file}`,
  );
}

const llmsTxt = readFileSync(resolve(distDir, "llms.txt"), "utf8");
assert.ok(llmsTxt.includes(`${PROD_URL}/docs/getting-started/`), "llms.txt missing getting-started");
assert.ok(llmsTxt.includes(`${PROD_URL}/docs/cli-reference/`), "llms.txt missing cli-reference");
assert.ok(llmsTxt.includes(`${PROD_URL}/docs/benchmarks/`), "llms.txt missing benchmarks");
assert.ok(
  llmsTxt.includes(`curl -fsSL ${PROD_URL}/install.sh | sh`) &&
    llmsTxt.includes(`irm ${PROD_URL}/install.ps1 | iex`) &&
    llmsTxt.includes("brew install spiritledsoftware/tap/aorta") &&
    llmsTxt.includes("npm install -g @spiritledsoftware/aorta"),
  "llms.txt missing curl, PowerShell, Homebrew, or npm install commands",
);

const llmsFull = readFileSync(resolve(distDir, "llms-full.txt"), "utf8");
assert.ok(llmsFull.length > 8_000, "llms-full.txt unexpectedly short");
assert.ok(llmsFull.includes("BLOOD_CPU=native blood build"), "llms-full.txt missing build command");
assert.ok(
  llmsFull.includes(`curl -fsSL ${PROD_URL}/install.sh | sh`) &&
    llmsFull.includes(`irm ${PROD_URL}/install.ps1 | iex`) &&
    llmsFull.includes("brew install spiritledsoftware/tap/aorta") &&
    llmsFull.includes("npm install -g @spiritledsoftware/aorta"),
  "llms-full.txt missing curl, PowerShell, Homebrew, or npm install commands",
);

const rootInstallSh = readFileSync(resolve(siteDir, "..", "install.sh"), "utf8");
const distInstallSh = readFileSync(resolve(distDir, "install.sh"), "utf8");
assert.ok(distInstallSh.startsWith("#!/bin/sh\n"), "dist/install.sh must start with #!/bin/sh");
assert.ok(
  distInstallSh.includes("spiritledsoftware/aorta"),
  "dist/install.sh must reference spiritledsoftware/aorta",
);
assert.equal(distInstallSh, rootInstallSh, "dist/install.sh must match root install.sh byte-for-byte");

const rootInstallPs1 = readFileSync(resolve(siteDir, "..", "install.ps1"), "utf8");
const distInstallPs1 = readFileSync(resolve(distDir, "install.ps1"), "utf8");
assert.ok(
  distInstallPs1.includes("spiritledsoftware/aorta"),
  "dist/install.ps1 must reference spiritledsoftware/aorta",
);
assert.equal(distInstallPs1, rootInstallPs1, "dist/install.ps1 must match root install.ps1 byte-for-byte");

const distRedirects = readFileSync(resolve(distDir, "_redirects"), "utf8");
assert.ok(
  /^\/install\s+\/install\.sh\s+301\b/m.test(distRedirects),
  "dist/_redirects must redirect /install to /install.sh with 301",
);

const distHeaders = readFileSync(resolve(distDir, "_headers"), "utf8");
assert.ok(
  distHeaders.includes("/install.sh") &&
    distHeaders.includes("/install.ps1") &&
    distHeaders.includes("Content-Type: text/plain; charset=utf-8"),
  "dist/_headers must configure text/plain headers for /install.sh and /install.ps1",
);

const robotsTxt = readFileSync(resolve(distDir, "robots.txt"), "utf8");
assert.ok(
  robotsTxt.includes("Allow: /") && robotsTxt.includes(`Sitemap: ${PROD_URL}/sitemap-index.xml`),
  "Production robots.txt must allow indexing and reference sitemap-index.xml",
);

const sitemapIndex = readFileSync(resolve(distDir, "sitemap-index.xml"), "utf8");
assert.ok(
  sitemapIndex.includes(`<loc>${PROD_URL}/sitemap-0.xml</loc>`),
  `sitemap-index.xml must reference ${PROD_URL}/sitemap-0.xml`,
);

const sitemap0 = readFileSync(resolve(distDir, "sitemap-0.xml"), "utf8");
assert.ok(!sitemap0.includes("http://aorta."), "sitemap-0.xml must only emit HTTPS URLs");
assert.ok(!sitemap0.includes("/404"), "sitemap-0.xml must not include 404");
const sitemapLocs = new Set([...sitemap0.matchAll(/<loc>([^<]+)<\/loc>/g)].map((m) => m[1]));
assert.ok(sitemapLocs.has(`${PROD_URL}/`), "sitemap-0.xml must include landing page");

const docsRoot = resolve(siteDir, "src/content/docs");
for (const file of walkFiles(docsRoot, /\.(md|mdx)$/)) {
  const rel = file
    .slice(docsRoot.length + 1)
    .replace(/\\/g, "/")
    .replace(/(?:\/|^)index\.(md|mdx)$/, "")
    .replace(/\.(md|mdx)$/, "");
  const docUrl = `${PROD_URL}/${rel ? `${rel}/` : ""}`;
  assert.ok(sitemapLocs.has(docUrl), `sitemap-0.xml missing doc route: ${docUrl}`);
}

const docsIndexHtml = readFileSync(resolve(distDir, "docs/index.html"), "utf8");
const docsGettingStartedHtml = readFileSync(resolve(distDir, "docs/getting-started/index.html"), "utf8");

function htmlToText(html) {
  return html
    .replace(/<script[\s\S]*?<\/script>/gi, " ")
    .replace(/<style[\s\S]*?<\/style>/gi, " ")
    .replace(/<[^>]+>/g, "")
    .replace(/&amp;/g, "&")
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">")
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'");
}

const landingText = htmlToText(indexHtml);
const gettingStartedText = htmlToText(docsGettingStartedHtml);
for (const [label, text] of [
  ["Landing page", landingText],
  ["Getting Started docs", gettingStartedText],
]) {
  assert.ok(
    text.includes(`curl -fsSL ${PROD_URL}/install.sh | sh`),
    `${label} missing curl install command`,
  );
  assert.ok(
    text.includes(`irm ${PROD_URL}/install.ps1 | iex`),
    `${label} missing PowerShell install command`,
  );
  assert.ok(
    text.includes("brew install spiritledsoftware/tap/aorta"),
    `${label} missing Homebrew install command`,
  );
  assert.ok(
    text.includes("npm install -g @spiritledsoftware/aorta"),
    `${label} missing npm install command`,
  );
  assert.ok(
    text.includes("npx @spiritledsoftware/aorta"),
    `${label} missing npx command`,
  );
}

for (const assetMatch of docsGettingStartedHtml.matchAll(/(?:href|src)="(\/_astro\/[^"]+)"/g)) {
  const assetPath = assetMatch[1].replace(/^\//, "");
  assert.ok(
    existsSync(resolve(distDir, assetPath)),
    `Referenced Astro asset missing from dist: ${assetPath}`,
  );
}
assert.ok(
  !indexHtml.includes('name="robots" content="noindex') &&
    !docsIndexHtml.includes('name="robots" content="noindex'),
  "Production HTML pages must not emit noindex robots meta tags",
);

console.log(
  "verify-dist: all static artifacts, brand/font assets, prose/CSS invariants, robots.txt, sitemap, and llms endpoints verified.",
);
