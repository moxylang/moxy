// The document every page shares: head, header, footer. Pages pass their own
// <main>; links are root-relative because the site is served from a domain root.

import { origin, site } from "../config.ts"
import { esc } from "../util/html.ts"
import type { Assets } from "../assets/index.ts"
import { footer } from "./footer.ts"
import { header, type Section } from "./header.ts"

export type Shell = {
  path: string // the URL path, "/docs/book/memory.html"
  title: string
  description: string
  section?: Section
  main: string
  scripts?: string[]
  head?: string
  bodyClass?: string
}

// read before the stylesheet paints, so a saved theme doesn't flash
const themeJs = `try{var t=localStorage.getItem("theme");if(t==="light"||t==="dark")document.documentElement.dataset.theme=t}catch(e){}`
const theme = `<script>${themeJs}</script>`

// nothing loads from another origin; the one inline script is allowed by its
// hash, and the playground needs to compile WebAssembly
const sha = new Bun.CryptoHasher("sha256").update(themeJs).digest("base64")
const csp = [
  "default-src 'self'",
  `script-src 'self' 'sha256-${sha}' 'wasm-unsafe-eval'`,
  "style-src 'self'",
  "img-src 'self'",
  "connect-src 'self'",
  "base-uri 'none'",
  "form-action 'self'",
  "object-src 'none'",
].join("; ")

export const shell = (a: Assets, s: Shell): string => {
  const title = s.title === site ? site : `${s.title} · ${site}`
  const url = origin + s.path
  const scripts = [a.site, ...(s.scripts ?? [])].map((src) => `<script type="module" src="${src}"></script>`).join("\n")
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="${csp}">
<title>${esc(title)}</title>
<meta name="description" content="${esc(s.description)}">
<meta name="theme-color" content="#0b0f18">
<link rel="canonical" href="${url}">
<meta property="og:title" content="${esc(title)}">
<meta property="og:description" content="${esc(s.description)}">
<meta property="og:type" content="website">
<meta property="og:url" content="${url}">
<link rel="icon" type="image/png" href="${a.favicon}">
${theme}
<link rel="stylesheet" href="${a.css}">
${s.head ?? ""}
</head>
<body${s.bodyClass ? ` class="${s.bodyClass}"` : ""}>
<a class="skip" href="#main">Skip to content</a>
${header(a, s.section)}
<main id="main">
${s.main}
</main>
${footer()}
${scripts}
</body>
</html>
`
}
