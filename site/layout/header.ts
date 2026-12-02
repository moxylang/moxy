// The top bar: the pixel wordmark, the site's sections, and the theme switch.
// Wide screens get the links in a row; narrow ones get the same links behind
// a labelled menu.

import { github } from "../config.ts"
import type { Assets } from "../assets/index.ts"

export type Section = "home" | "docs" | "playground" | "benchmarks" | "changelog"

const links: [Section | "github", string, string][] = [
  ["docs", "/docs/", "Docs"],
  ["playground", "/playground/", "Playground"],
  ["benchmarks", "/benchmarks/", "Benchmarks"],
  ["changelog", "/changelog/", "Changelog"],
  ["github", github, "GitHub"],
]

const nav = (current?: Section) =>
  links.map(([id, href, label]) => `<a href="${href}"${id === current ? ' aria-current="page"' : ""}>${label}</a>`).join("")

export const header = (a: Assets, current?: Section): string => `<header class="top">
<div class="wrap">
<a class="brand" href="/"${current === "home" ? ' aria-current="page"' : ""}><img class="on-dark" src="${a.wordmarkDark}" width="108" height="28" alt="Moxy"><img class="on-light" src="${a.wordmarkLight}" width="108" height="28" alt="Moxy"></a>
<nav class="sitenav" aria-label="Site">${nav(current)}</nav>
<details class="menu"><summary>Menu</summary><nav aria-label="Site">${nav(current)}</nav></details>
<button class="theme" type="button" data-theme-toggle hidden aria-label="Switch to the light theme">Light</button>
</div>
</header>`
