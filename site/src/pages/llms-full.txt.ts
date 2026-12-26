import type { APIRoute } from "astro";
import { docUrl, getOrderedDocs } from "../lib/docs-order";
import { PROD_URL } from "../lib/site";

export const GET: APIRoute = async () => {
  const entries = await getOrderedDocs();

  const sections = [
    "# Aorta Full Documentation Corpus",
    "",
    `Source: ${PROD_URL}/docs/`,
    `Installer: ${PROD_URL}/install.sh`,
    `Windows installer: ${PROD_URL}/install.ps1`,
    `Index: ${PROD_URL}/llms.txt`,
    "",
    ...entries.flatMap((entry) => [
      "---",
      "",
      `# ${entry.data.title}`,
      `URL: ${docUrl(entry.id)}`,
      entry.data.description ? `Summary: ${entry.data.description}` : "",
      "",
      (entry.body ?? "").trim(),
      "",
    ]),
  ];

  return new Response(sections.join("\n"), {
    headers: { "Content-Type": "text/plain; charset=utf-8" },
  });
};
