// Renders the repository's markdown: the docs under /docs/, plus the
// benchmarks and changelog pages, which get their own sections of the site.

import { readFileSync } from "node:fs"
import { join } from "node:path"
import type { Assets } from "../assets/index.ts"
import { chart } from "../bench/chart.ts"
import { ghBlob, repoRoot } from "../config.ts"
import { shell } from "../layout/index.ts"
import type { Section } from "../layout/header.ts"
import { render, type Rendered } from "../markdown/index.ts"
import { highlightC } from "../markdown/highlight.ts"
import { write } from "../util/write.ts"
import { landing } from "./landing.ts"
import { linker } from "./links.ts"
import { blurbs, groups, labels, moved } from "./nav.ts"
import { docPage, type NavGroup, type NavItem } from "./page.ts"
import { collect, outPath, url } from "./paths.ts"
import { entries, type Entry } from "./search.ts"

const sections: Record<string, Section> = { "docs/benchmarks.md": "benchmarks", "docs/changes.md": "changelog" }

const describe = (title: string, html: string): string => {
  const first = html.match(/<p>([\s\S]*?)<\/p>/)?.[1].replace(/<[^>]+>/g, "").replace(/\s+/g, " ").trim() ?? title
  return first.length > 160 ? first.slice(0, 157).replace(/\s\S*$/, "") + "…" : first
}

export const buildDocs = (a: Assets): { pages: number; index: Entry[] } => {
  const sources = collect()
  const known = new Set(sources)

  const rendered = new Map<string, Rendered>()
  const titles = new Map<string, string>()
  for (const src of sources) {
    const text = readFileSync(join(repoRoot, src), "utf8")
    const r = src.endsWith(".ebnf")
      ? { html: `<h1 id="grammar">Grammar</h1>\n<pre><code class="lang-ebnf">${highlightC(text)}</code></pre>\n`, headings: [], title: "Grammar" }
      : render(text, linker(known, src))
    rendered.set(src, r)
    titles.set(src, labels[src] ?? (r.title || src))
  }

  const listed = new Set(groups.flatMap((g) => g.pages))
  const extra = sources.filter((s) => !listed.has(s))
  const all = extra.length ? [...groups, { title: "More", pages: extra }] : groups
  const order = all.flatMap((g) => g.pages).filter((p) => known.has(p))
  const item = (p: string, src = ""): NavItem => ({ label: titles.get(p)!, href: url(outPath(p)), current: p === src })
  const navFor = (src: string): NavGroup[] =>
    all.map((g) => ({ title: g.title, items: g.pages.filter((p) => known.has(p)).map((p) => item(p, src)) }))

  const index: Entry[] = []
  for (const src of sources) {
    const r = rendered.get(src)!
    const out = outPath(src)
    const href = url(out)
    const own = moved[src] !== undefined
    const at = order.indexOf(src)
    const title = titles.get(src)!
    index.push(...entries(title, href, r.html))
    write(
      out,
      shell(a, {
        path: href,
        title,
        description: describe(title, r.html),
        section: sections[src] ?? "docs",
        scripts: own ? [] : [a.search],
        main: docPage({
          body: src === "docs/benchmarks.md" ? r.html.replace('<h2 id="results">', `${chart()}\n<h2 id="results">`) : r.html,
          nav: navFor(src),
          headings: r.headings,
          edit: ghBlob + src,
          prev: !own && at > 0 ? item(order[at - 1]) : undefined,
          next: !own && at >= 0 && at < order.length - 1 ? item(order[at + 1]) : undefined,
          sidebar: !own,
        }),
      }),
    )
  }

  write("docs/index.html", landing(a, navFor(""), all, titles, blurbs))
  write("docs/search.json", JSON.stringify(index))
  // the grammar as a plain file too, for links that point at it
  write("docs/grammar.ebnf", readFileSync(join(repoRoot, "docs/grammar.ebnf"), "utf8"))
  return { pages: sources.length + 1, index }
}
