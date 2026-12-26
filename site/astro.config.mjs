import { defineConfig } from "astro/config";
import starlight from "@astrojs/starlight";

export default defineConfig({
  site: "https://aorta.spiritledsoftware.com",
  output: "static",
  integrations: [
    starlight({
      title: "aorta",
      description:
        "A 14 MB JavaScript, TypeScript, WebAssembly, and Node.js-compatible runtime written in pure Blood with a pure-Blood ARM64 JIT, TLS 1.3, and 100% V8 and Node.js suite compliance.",
      favicon: "/favicon.svg",
      disable404Route: true,
      logo: {
        src: "./src/assets/aorta-icon-dark.svg",
        alt: "aorta",
      },
      social: [
        {
          icon: "github",
          label: "GitHub",
          href: "https://github.com/spiritledsoftware/aorta",
        },
      ],
      editLink: {
        baseUrl: "https://github.com/spiritledsoftware/aorta/edit/main/site/",
      },
      customCss: [
        "./src/styles/fonts.css",
        "./src/styles/tokens.css",
        "./src/styles/starlight-theme.css",
      ],
      expressiveCode: {
        themes: ["starlight-dark"],
        useStarlightDarkModeSwitch: false,
      },
      components: {
        Head: "./src/components/starlight/Head.astro",
        SiteTitle: "./src/components/starlight/SiteTitle.astro",
        ThemeSelect: "./src/components/starlight/ThemeSelect.astro",
      },
      head: [
        {
          tag: "meta",
          attrs: {
            property: "og:image",
            content: "https://aorta.spiritledsoftware.com/og-image.png",
          },
        },
        {
          tag: "meta",
          attrs: { name: "twitter:card", content: "summary_large_image" },
        },
        {
          tag: "meta",
          attrs: {
            name: "twitter:image",
            content: "https://aorta.spiritledsoftware.com/og-image.png",
          },
        },
        {
          tag: "link",
          attrs: {
            rel: "apple-touch-icon",
            href: "/apple-touch-icon.png",
          },
        },
      ],
      sidebar: [
        {
          label: "Start Here",
          items: [
            { label: "Overview", slug: "docs" },
            { label: "Getting Started", slug: "docs/getting-started" },
          ],
        },
        {
          label: "Reference",
          items: [
            { label: "CLI Reference", slug: "docs/cli-reference" },
            { label: "Node & Web APIs", slug: "docs/node-and-web-apis" },
          ],
        },
        {
          label: "Internals & Performance",
          items: [
            { label: "Benchmarks", slug: "docs/benchmarks" },
            { label: "Architecture", slug: "docs/architecture" },
          ],
        },
      ],
    }),
  ],
});
