import type { APIRoute } from "astro";
import { docUrl, getOrderedDocs } from "../lib/docs-order";
import { PROD_URL, REPO_URL } from "../lib/site";

export const GET: APIRoute = async () => {
  const entries = await getOrderedDocs();

  const lines = [
    "# Aorta",
    "",
    "> A 16 MB JavaScript, TypeScript, WebAssembly, Node.js-compatible runtime, and built-in package manager written in pure Blood with native ARM64 and x86_64 JS JITs, ARM64 Wasm JIT, RFC 8446 TLS 1.3, 5.67 ms direct-native cold start (5.53 MB RSS), drop-in pnpm/bun/npm lockfile support with plain-text aorta.lock, aorta migrate, --aorta force-runtime flag, 5.1x less RAM than Node, and 6,360 / 6,360 passing V8 and Node.js suite tests.",
    "",
    `- Website: ${PROD_URL}/`,
    `- Installer script (macOS/Linux): ${PROD_URL}/install.sh`,
    `- Installer script (Windows): ${PROD_URL}/install.ps1`,
    `- Full documentation corpus: ${PROD_URL}/llms-full.txt`,
    `- Repository: ${REPO_URL}`,
    "",
    "## Install",
    "",
    `- Shell script (macOS Apple Silicon & Linux): \`curl -fsSL ${PROD_URL}/install.sh | sh\``,
    `- PowerShell (Windows x86_64): \`irm ${PROD_URL}/install.ps1 | iex\``,
    "- Homebrew: `brew install spiritledsoftware/tap/aorta`",
    "- npm: `npm install -g @spiritledsoftware/aorta`",
    '- npx: `npx @spiritledsoftware/aorta -e "console.log(2 + 2)"`',
    "",
    "## Documentation",
    "",
    ...entries.map((entry) => {
      const desc = entry.data.description ? `: ${entry.data.description}` : "";
      return `- [${entry.data.title}](${docUrl(entry.id)})${desc}`;
    }),
    "",
  ];

  return new Response(lines.join("\n"), {
    headers: { "Content-Type": "text/plain; charset=utf-8" },
  });
};
