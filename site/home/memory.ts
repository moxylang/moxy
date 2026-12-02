// The memory model in one paragraph, what it doesn't check, and the
// compiler's own account of what it removed from a real function.

import { join } from "node:path"
import { moxy } from "../config.ts"
import { emit } from "./emit.ts"
import { cmd, panel } from "./panel.ts"

// ownership decisions for reverse(), the function shown
const explain = (): string => {
  const dir = join(import.meta.dir, "samples")
  const r = Bun.spawnSync([moxy(), "emit", "--explain-ownership", "owned.mxy"], { cwd: dir })
  if (r.exitCode !== 0) throw new Error(`moxy emit --explain-ownership failed:\n${r.stderr}`)
  return r.stderr
    .toString()
    .split("\n")
    .filter((l) => Number(l.split(":")[1]) <= 16 && l.trim())
    .join("\n")
}

export const memory = (): string => {
  const s = emit("owned")
  return `<section class="memory" aria-labelledby="memory-title">
<div class="wrap">
<h2 id="memory-title">No <code>malloc</code>, no <code>free</code>, and what that costs</h2>
<div class="memory-grid">
<div class="memory-text">
<p>Strings, lists, maps, closures and <code>ref struct</code> objects are reference counted and freed when the last reference goes. Lists, maps and strings are values with copy-on-write; <code>ref struct</code> objects are shared, and <code>weak</code> fields break cycles (the compiler warns about types that can form one, and <code>--cycles</code> adds a collector). The compiler removes counting it can prove unneeded: a last use moves instead of retaining, arguments are lent to callees that don't write them, and a uniquely held object is reused in place. A <code>gate { }</code> block puts everything made inside it in one arena, freed in a single step at the closing brace, and copies out whatever leaves. Counts stay plain until a value crosses threads, then become atomic.</p>
<p>What isn't checked: raw C pointers aren't tracked, so a pointer must not outlive what it points at. <code>goto</code> skips cleanup (the compiler warns). Unions can't hold managed values. Memory that C code owns and frees stays manual. A value that escapes a gate in a way the compiler missed is caught only in debug builds and under <code>moxy test --gate-stress</code>; release builds don't check. And a program that uses a gate anywhere pays a run-time check on stores, 10 to 18% on allocation-heavy benchmarks.</p>
<p><a href="/docs/book/memory.html">Memory management</a>, with the exact rules and a comparison with Swift, Rust and Go.</p>
</div>
<div class="memory-exhibit">
${panel({ label: "owned.mxy", lang: "mxy", code: s.source, cls: "src" })}
${panel({ label: cmd("moxy emit --explain-ownership owned.mxy"), lang: "text", code: explain(), out: true })}
</div>
</div>
</div>
</section>`
}
