// Adoption: the real order of operations, the real output of `moxy fix` on
// the fixture its tests use, and what happened when a real library was moved.

import { join } from "node:path"
import { moxy, repoRoot } from "../config.ts"
import { cmd, panel } from "./panel.ts"

const fix = () => {
  const dir = join(repoRoot, "tests", "fix")
  const r = Bun.spawnSync([moxy(), "fix", "combined.mxy"], { cwd: dir })
  if (r.exitCode !== 0) throw new Error(`moxy fix failed:\n${r.stderr}`)
  return { diff: r.stdout.toString().trimEnd(), summary: r.stderr.toString().trim() }
}

export const adopt = (): string => {
  const f = fix()
  return `<section class="adopt" aria-labelledby="adopt-title">
<div class="wrap">
<div class="adopt-grid">
<div class="adopt-text">
<h2 id="adopt-title">Move a C project over one file at a time</h2>
<ol class="steps">
<li><p>Pick a leaf file and rename it: <code>words.c</code> becomes <code>words.mxy</code>. Keep its header; the rest of the project still compiles against it.</p></li>
<li><p>Teach the build to run <code>moxy emit words.mxy -o words.c</code>. The guide has Make, CMake and Meson recipes.</p></li>
<li><p>Run <code>moxy fix</code>. It previews the mechanical rewrites as a diff: <code>goto cleanup</code> to <code>defer</code>, realloc-grown arrays to lists, <code>char</code> buffers to strings, <code>printf</code> to <code>print</code>. <code>--write</code> applies them.</p></li>
<li><p>Rewrite the rest by hand where it pays, then pick the next file. You can stop after any of them.</p></li>
</ol>
<p><a href="/docs/guide/adoption.html">Adding Moxy to an existing C project</a></p>
</div>
${panel({ label: cmd("moxy fix combined.mxy"), meta: "tests/fix", lang: "diff", code: f.diff, out: true, foot: f.summary, cls: "fix" })}
</div>

<div class="port">
<div class="port-text">
<h3>The test case: cJSON</h3>
<p>cJSON is one 3,206-line C file. Renamed to <code>.mxy</code>, it did not compile at first: the port forced four compiler fixes, and two of the problems were silent miscompilations of valid C that only cJSON's own test suite caught. With those fixed, all of its tests pass against the generated C. Then the parser and printer were rewritten in Moxy.</p>
<p><a href="/docs/port.html">The full port write-up</a></p>
</div>
<div class="port-figures">
<table class="figures">
<caption class="visually-hidden">cJSON ported to Moxy, from docs/port.md</caption>
<thead><tr><th scope="col"></th><th scope="col">cJSON core (C)</th><th scope="col">Moxy port</th></tr></thead>
<tbody>
<tr><th scope="row">Lines, without brace-only lines</th><td>807</td><td>430</td></tr>
<tr><th scope="row">Allocations, frees and <code>goto fail</code></th><td>71</td><td>0</td></tr>
<tr><th scope="row">Parse and print, 6.2&nbsp;MB document</th><td>1269&nbsp;ms</td><td>1277&nbsp;ms (1.01x)</td></tr>
<tr><th scope="row">Parse alone</th><td>212&nbsp;ms</td><td>272&nbsp;ms (about 1.3x slower)</td></tr>
</tbody>
</table>
<p class="worse">Where it was worse: <code>moxy fix</code> changed nothing, because cJSON's cleanup runs only on failure and <code>defer</code> runs on every exit. Keeping cJSON's C API on top of the port costs 1.25x the time and 1.5x the memory, and that layer is still manual C. Each emitted file embeds the runtime, so objects are 2.5x the size. Timings are from a shared, loaded machine; the page says how much is noise.</p>
</div>
</div>
</div>
</section>`
}
