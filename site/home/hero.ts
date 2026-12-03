// The first screen: what Moxy is in two sentences, and a real compile of a
// real program, source beside the C the compiler wrote for it.

import { emit } from "./emit.ts"
import { cmd, count, panel } from "./panel.ts"

export const hero = (): string => {
  const s = emit("shapes")
  return `<section class="hero" aria-labelledby="hero-title">
<div class="wrap">
<div class="hero-text">
<p class="label">C11 superset <span aria-hidden="true">/</span> compiles to C <span aria-hidden="true">/</span> MIT</p>
<h1 id="hero-title">Giving C Super&nbsp;Powers.</h1>
<div class="hero-side">
<p class="lede">Moxy is C with strings, lists, maps, <code>match</code>, <code>Result</code>, closures and automatic memory management added. It compiles to readable C11, and ordinary C compiles unchanged in a <code>.mxy</code> file, so a project can move over one file at a time.</p>
<p class="actions"><a class="btn primary" href="#install">Install Moxy</a><a class="btn" href="/playground/">Compile in the browser</a></p>
</div>
</div>
<div class="exhibit">
<div class="pair">
<div class="pair-side">
${panel({ label: `${s.name}.mxy`, meta: `${count(s.source)} lines`, lang: "mxy", code: s.source, cls: "src" })}
<p class="exhibit-note">The C excerpt was written by the compiler when this site was built, and cut only by leaving things out: ${s.left}. The runtime is embedded, so the file builds with any C11 compiler and needs no Moxy install.</p>
</div>
${panel({ label: cmd(`moxy emit ${s.name}.mxy`), meta: `excerpt of ${s.total.toLocaleString("en-US")} lines`, lang: "c", code: s.c, out: true, cls: "gen" })}
</div>
</div>
</div>
</section>`
}
