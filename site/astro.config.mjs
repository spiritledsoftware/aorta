import { defineConfig } from "astro/config";
import starlight from "@astrojs/starlight";

export default defineConfig({
  site: "https://aorta.spiritledsoftware.com",
  output: "static",
  integrations: [
    starlight({
      title: "aorta",
      description:
        "One 16 MB JavaScript, TypeScript, WebAssembly, and Node.js runtime with a built-in package manager, ARM64 and x86_64 JITs, pure-Blood TLS 1.3, and 6,360 / 6,360 passing V8 and Node.js tests.",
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
          label: "Start here",
          items: [
            { label: "Overview", slug: "docs" },
            { label: "Getting started", slug: "docs/getting-started" },
          ],
        },
        {
          label: "Reference",
          items: [
            { label: "CLI reference", slug: "docs/cli-reference" },
            { label: "Node and Web APIs", slug: "docs/node-and-web-apis" },
          ],
        },
        {
          label: "Internals and performance",
          items: [
            { label: "Benchmarks", slug: "docs/benchmarks" },
            { label: "Architecture", slug: "docs/architecture" },
          ],
        },
      ],
    }),
  ],
});
