// A docs page: the sidebar of every page, the article, and "on this page".
// Narrow screens get the sidebar behind a labelled disclosure above the article.

import type { Heading } from "../markdown/index.ts"
import { esc } from "../util/html.ts"

export type NavItem = { label: string; href: string; current: boolean }
export type NavGroup = { title: string; items: NavItem[] }

export type DocPage = {
  body: string
  nav: NavGroup[]
  headings: Heading[]
  edit?: string
  prev?: NavItem
  next?: NavItem
  sidebar?: boolean // false for the pages with their own section (benchmarks, changelog)
  before?: string // HTML placed before the article body
}

const navHtml = (nav: NavGroup[]) =>
  nav
    .map(
      (g) =>
        `<h2 class="label">${esc(g.title)}</h2><ul>` +
        g.items.map((i) => `<li><a href="${i.href}"${i.current ? ' aria-current="page"' : ""}>${esc(i.label)}</a></li>`).join("") +
        "</ul>",
    )
    .join("")

const tocHtml = (headings: Heading[]) => {
  const toc = headings.filter((h) => h.depth === 2 || h.depth === 3)
  if (toc.length < 3) return ""
  return `<nav class="toc" aria-label="On this page"><h2 class="label">On this page</h2><ul>${toc
    .map((h) => `<li class="d${h.depth}"><a href="#${h.id}">${esc(h.text)}</a></li>`)
    .join("")}</ul></nav>`
}

const search = `<form class="search" role="search" data-search hidden action="/docs/">
<label class="visually-hidden" for="q">Search the docs</label>
<input id="q" type="search" placeholder="Search the docs" autocomplete="off" spellcheck="false" aria-describedby="q-status" aria-controls="q-results">
<p id="q-status" class="search-status" aria-live="polite"></p>
<ul id="q-results" class="search-results" hidden></ul>
</form>`

const pager = (p: DocPage) =>
  p.prev || p.next
    ? `<nav class="pager" aria-label="Previous and next">${p.prev ? `<a class="prev" href="${p.prev.href}"><span class="label">Previous</span>${esc(p.prev.label)}</a>` : "<span></span>"}${p.next ? `<a class="next" href="${p.next.href}"><span class="label">Next</span>${esc(p.next.label)}</a>` : ""}</nav>`
    : ""

export const docPage = (p: DocPage): string => {
  const side = p.sidebar !== false
  return `<div class="wrap docs${side ? "" : " wide"}">
${side ? `<aside class="docs-side" aria-label="Documentation"><nav aria-label="Documentation">${navHtml(p.nav)}</nav></aside>` : ""}
<div class="docs-main">
${side ? `<details class="docs-menu"><summary>Docs contents</summary><nav aria-label="Documentation">${navHtml(p.nav)}</nav></details>` : ""}
${side ? search : ""}
<article class="prose">
${p.before ?? ""}
${p.body}
</article>
${pager(p)}
${p.edit ? `<p class="edit"><a href="${p.edit}">Edit this page on GitHub</a></p>` : ""}
</div>
${tocHtml(p.headings)}
</div>`
}

export { navHtml }
