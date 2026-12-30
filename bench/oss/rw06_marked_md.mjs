
import { marked } from "marked";

const section = `
## Architecture Section #IDX

This paragraph describes **high-throughput** _JavaScript_ pipelines with \`inline_code(x, y)\` and [reference links](https://example.com/docs/section-#IDX).

| Metric | Aorta | Bun | Node |
| --- | ---: | ---: | ---: |
| Startup | 12ms | 14ms | 38ms |
| Throughput | 980k/s | 910k/s | 640k/s |

- First bullet item with \`code_snippet\`
- Second bullet item with **bold** and *italic*
- Third bullet item referencing [API](#api-#IDX)

\`\`\`ts
export function processBatch<T>(items: T[], fn: (x: T) => number): number {
  let sum = 0;
  for (let i = 0; i < items.length; i++) sum += fn(items[i]);
  return sum;
}
\`\`\`
`;
let doc = "# Complete Engine Manual\n";
for (let i = 0; i < 450; i++) doc += section.replaceAll("#IDX", String(i));
const html = marked.parse(doc);
console.log(doc.length, html.length);
