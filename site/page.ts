import type { Heading } from "./render.ts";

export type NavItem = { label: string; href: string; current: boolean };
export type NavGroup = { title: string; items: NavItem[] };

const esc = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");

export function page(o: {
  title: string;
  site: string;
  root: string; // relative path from this page to the site root, "" or "../"
  body: string;
  nav: NavGroup[];
  headings: Heading[];
  edit?: string;
}): string {
  const nav = o.nav
    .map(
      (g) =>
        `<div class="group"><h2>${esc(g.title)}</h2><ul>` +
        g.items
          .map((i) => `<li><a href="${i.href}"${i.current ? ' aria-current="page"' : ""}>${esc(i.label)}</a></li>`)
          .join("") +
        "</ul></div>",
    )
    .join("");
  const toc = o.headings.filter((h) => h.depth === 2 || h.depth === 3);
  const tocHtml =
    toc.length > 2
      ? `<aside class="toc"><h2>On this page</h2><ul>` +
        toc.map((h) => `<li class="d${h.depth}"><a href="#${h.id}">${esc(h.text)}</a></li>`).join("") +
        "</ul></aside>"
      : "";
  const title = o.title && o.title !== o.site ? `${esc(o.title)} · ${esc(o.site)}` : esc(o.site);
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${title}</title>
<link rel="stylesheet" href="${o.root}style.css">
</head>
<body>
<header>
<a class="brand" href="${o.root}index.html">${esc(o.site)}</a>
<details class="menu"><summary>Menu</summary><nav>${nav}</nav></details>
</header>
<div class="layout">
<nav class="side">${nav}</nav>
<main><article>
${o.body}
${o.edit ? `<p class="edit"><a href="${o.edit}">Edit this page on GitHub</a></p>` : ""}
</article></main>
${tocHtml}
</div>
</body>
</html>
`;
}
