// What you stop writing: the README's table of C busywork and its Moxy
// replacement, beside four compiled examples.

import { emit } from "./emit.ts"
import { cmd, panel } from "./panel.ts"

const swaps: [string, string][] = [
  ['string s = "hi " + name;', "<code>malloc</code>, <code>strcpy</code>, <code>strcat</code>, and remembering to <code>free</code>"],
  ["print(x, y, list)", "<code>printf</code> with the right format codes"],
  ["int[] xs = [1, 2, 3]; xs.push(4);", "a struct with <code>data</code>/<code>len</code>/<code>cap</code> and <code>realloc</code>"],
  ['map[string, int] m = {"a": 1};', "a hash table library"],
  ["enum Shape { Circle(double r) } + match", "a tag enum, a union, and a <code>switch</code>"],
  ["Result<int> parse(string s)", "out-parameters and error codes"],
  ["(int x) => x + k", "a function plus a context struct"],
  ["async / Future<T> / await", "callbacks, event loops, pthread boilerplate"],
  ["actor Cache { ... }", "a mutex around every shared field"],
  ["defer fclose(f);", "<code>goto cleanup</code>"],
]

const tabs: [string, string][] = [
  ["words", "Strings and maps"],
  ["errors", "Errors"],
  ["closures", "Closures"],
  ["gates", "Gates"],
]

const esc = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")

export const tour = (): string => {
  const samples = tabs.map(([name, title]) => ({ title, s: emit(name) }))
  return `<section class="tour" aria-labelledby="tour-title">
<div class="wrap">
<h2 id="tour-title">What you stop writing</h2>
<div class="tour-grid">
<table class="swaps">
<thead><tr><th scope="col">You write</th><th scope="col">Instead of</th></tr></thead>
<tbody>
${swaps.map(([m, c]) => `<tr><td><code>${esc(m)}</code></td><td>${c}</td></tr>`).join("\n")}
</tbody>
</table>
<div class="tabs" data-tabs>
<div role="tablist" aria-label="Examples">
${samples.map(({ title, s }, i) => `<button role="tab" type="button" id="tab-${s.name}" aria-controls="ex-${s.name}" aria-selected="${i === 0}">${title}</button>`).join("")}
</div>
${samples
  .map(
    ({ title, s }) => `<div class="example" id="ex-${s.name}" role="tabpanel" aria-labelledby="tab-${s.name}">
<h3 class="example-title">${title}</h3>
${panel({ label: `${s.name}.mxy`, lang: "mxy", code: s.source, cls: "src" })}
${panel({ label: cmd(`moxy emit ${s.name}.mxy`), meta: "excerpt", lang: "c", code: s.c, out: true, cls: "gen" })}
</div>`,
  )
  .join("\n")}
</div>
</div>
<p class="more">Every feature, with the C each one becomes: the <a href="/docs/book/reference.html">language reference</a>. Learning from zero: the <a href="/docs/tutorial/start.html">tutorial</a>.</p>
</div>
</section>`
}
