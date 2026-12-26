import { getCollection } from "astro:content";
import { PROD_URL } from "./site";

export const DOCS_ORDER = [
  "docs",
  "docs/getting-started",
  "docs/cli-reference",
  "docs/node-and-web-apis",
  "docs/benchmarks",
  "docs/architecture",
] as const;

export function docUrl(id: string): string {
  const normalized = id.replace(/\/index$/, "");
  return `${PROD_URL}/${normalized}/`;
}

export async function getOrderedDocs() {
  const entries = await getCollection("docs");
  return entries.sort((a, b) => {
    const aNorm = a.id.replace(/\/index$/, "");
    const bNorm = b.id.replace(/\/index$/, "");
    const aIdx = DOCS_ORDER.indexOf(aNorm as (typeof DOCS_ORDER)[number]);
    const bIdx = DOCS_ORDER.indexOf(bNorm as (typeof DOCS_ORDER)[number]);
    const diff = (aIdx === -1 ? 999 : aIdx) - (bIdx === -1 ? 999 : bIdx);
    return diff !== 0 ? diff : a.id.localeCompare(b.id);
  });
}
