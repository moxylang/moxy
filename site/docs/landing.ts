// /docs/: where to start, then every page by group.

import type { Assets } from "../assets/index.ts"
import { shell } from "../layout/index.ts"
import { esc } from "../util/html.ts"
import type { Group } from "./nav.ts"
import { docPage, type NavGroup } from "./page.ts"
import { outPath, url } from "./paths.ts"

export const landing = (a: Assets, nav: NavGroup[], groups: Group[], titles: Map<string, string>, blurbs: Record<string, string>): string => {
  const body = `<h1 id="docs">Documentation</h1>
<p class="lede">New to Moxy: start with the <a href="/docs/tutorial/start.html">tutorial</a>. Bringing it into C you already have: <a href="/docs/guide/adoption.html">adopting Moxy</a>. Looking something up: the <a href="/docs/book/reference.html">language reference</a>, or search above.</p>
${groups
  .map(
    (g) => `<h2 id="${g.title.toLowerCase()}">${esc(g.title)}</h2>
<dl class="index">
${g.pages
  .filter((p) => titles.has(p))
  .map((p) => `<dt><a href="${url(outPath(p))}">${esc(titles.get(p)!)}</a></dt>${blurbs[p] ? `<dd>${esc(blurbs[p])}</dd>` : ""}`)
  .join("\n")}
</dl>`,
  )
  .join("\n")}`
  return shell(a, {
    path: "/docs/",
    title: "Documentation",
    description: "The Moxy tutorial, language reference, memory model, diagnostics and guides.",
    section: "docs",
    scripts: [a.search],
    main: docPage({ body, nav, headings: [] }),
  })
}
