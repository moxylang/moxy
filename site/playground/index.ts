// /playground/: the browser playground (playground/src) inside the site's
// frame. The same script and wasm build as `make playground`; only the page
// around them is the site's. The wasm file is fingerprinted like the other assets.

import { existsSync, readFileSync } from "node:fs"
import { join } from "node:path"
import { bundle, put, type Assets } from "../assets/index.ts"
import { repoRoot, wasm } from "../config.ts"
import { shell } from "../layout/index.ts"
import { write } from "../util/write.ts"

const main = `<div class="play">
<div class="wrap play-bar">
<h1 class="label">Playground <span aria-hidden="true">/</span> Moxy to C in the browser</h1>
<div class="play-controls">
<label>Example <select id="example"></select></label>
<label class="check"><input type="checkbox" id="lines"> <code>#line</code> directives</label>
<label class="check"><input type="checkbox" id="runtime"> Show the runtime</label>
<output id="status">Loading the compiler…</output>
</div>
</div>
<div class="wrap play-panes">
<section class="panel src" aria-labelledby="src-label">
<h2 class="panel-head"><span class="label path" id="src-label">main.mxy</span><span class="label">Tab indents</span></h2>
<textarea id="source" spellcheck="false" autocapitalize="off" autocomplete="off" disabled aria-labelledby="src-label"></textarea>
</section>
<section class="panel out" aria-labelledby="c-label">
<h2 class="panel-head"><span class="label path" id="c-label">main.c</span><button id="copy" type="button">Copy C</button></h2>
<pre id="diagnostics" hidden></pre>
<pre id="c" tabindex="0" aria-labelledby="c-label" aria-live="off"></pre>
</section>
</div>
<p class="wrap play-note">The compiler runs here as WebAssembly and only translates Moxy to C; the program doesn't run in the browser. Copy the C and build it with any C11 compiler (<code>cc main.c</code>), or <a href="/#install">install Moxy</a> and use <code>moxy run main.mxy</code>. The URL keeps your code, so a link reproduces it.</p>
<noscript><p class="wrap play-note">The playground needs JavaScript and WebAssembly.</p></noscript>
</div>`

export const buildPlayground = async (a: Assets): Promise<boolean> => {
  const have = existsSync(wasm)
  if (!have) console.warn(`  warning: no ${wasm}; the playground page will say the compiler is missing (make build/playground/moxy.wasm)`)
  const wasmUrl = have ? put("moxy", "wasm", readFileSync(wasm)) : "/assets/missing.wasm"
  const js = put("playground", "js", await bundle(join(repoRoot, "playground", "src", "main.ts")))
  const page = shell(a, {
    path: "/playground/",
    title: "Playground",
    description: "Write Moxy and see the C it compiles to, in your browser. The compiler runs locally as WebAssembly.",
    section: "playground",
    bodyClass: "playground",
    scripts: [js],
    main,
  }).replace('<html lang="en">', `<html lang="en" data-wasm="${wasmUrl}">`)
  write("playground/index.html", page)
  return have
}
