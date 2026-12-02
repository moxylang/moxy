// Which markdown files become pages, and where each one is served.

import { existsSync, readdirSync, statSync } from "node:fs"
import { join, posix } from "node:path"
import { repoRoot } from "../config.ts"
import { moved } from "./nav.ts"

// repo-relative posix path of every source page
export const collect = (): string[] => {
  const found = ["README.md", "CONTRIBUTING.md", "ROADMAP.md"].filter((p) => existsSync(join(repoRoot, p)))
  const walk = (dir: string) => {
    for (const name of readdirSync(join(repoRoot, dir)).sort()) {
      const rel = posix.join(dir, name)
      if (statSync(join(repoRoot, rel)).isDirectory()) walk(rel)
      else if (name.endsWith(".md") || name.endsWith(".ebnf")) found.push(rel)
    }
  }
  walk("docs")
  return found
}

// the file a source page is written to, relative to the site root
export const outPath = (src: string): string => {
  if (moved[src]) return moved[src]
  if (src === "README.md") return "docs/overview.html"
  if (src === "CONTRIBUTING.md" || src === "ROADMAP.md") return `docs/${src.replace(".md", "").toLowerCase()}.html`
  if (src.endsWith("/README.md")) return src.slice(0, -"README.md".length) + "index.html"
  return src.replace(/\.(md|ebnf)$/, ".html")
}

// the URL for a file path: directory indexes drop "index.html"
export const url = (out: string): string => "/" + out.replace(/(^|\/)index\.html$/, "$1")
