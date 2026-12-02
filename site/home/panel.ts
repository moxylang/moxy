// A code panel: a head naming the file or the command that produced it, and
// the code. `out` marks text a tool wrote (scanlines or printer bands).

import { highlight } from "../markdown/highlight.ts"
import { esc } from "../util/html.ts"

export type Panel = {
  label: string // the head, already HTML
  meta?: string // right side of the head
  lang: string
  code: string
  out?: boolean
  foot?: string
  cls?: string
}

export const panel = (p: Panel): string => `<figure class="panel${p.out ? " out" : ""}${p.cls ? ` ${p.cls}` : ""}">
<figcaption class="panel-head"><span class="label path">${p.label}</span>${p.meta ? `<span class="label">${p.meta}</span>` : ""}</figcaption>
<pre tabindex="0"><code class="lang-${p.lang}">${highlight(p.lang, p.code)}</code></pre>
${p.foot ? `<p class="panel-foot">${p.foot}</p>` : ""}</figure>`

export const cmd = (s: string): string => `<b>$</b> ${esc(s)}`

export const count = (s: string): number => s.split("\n").length
