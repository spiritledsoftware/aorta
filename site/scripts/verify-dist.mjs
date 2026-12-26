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
  indexHtml.includes('id="tab-bun-node"') &&
    indexHtml.includes('id="tab-ram-cpu"') &&
    indexHtml.includes('id="tab-jsc"'),
  "Landing page must include all three benchmark tabs",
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

const llmsFull = readFileSync(resolve(distDir, "llms-full.txt"), "utf8");
assert.ok(llmsFull.length > 8_000, "llms-full.txt unexpectedly short");
assert.ok(llmsFull.includes("BLOOD_CPU=native blood build"), "llms-full.txt missing build command");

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
