// The benchmarks page's summary: every language on every program, time as a
// ratio to C, drawn in block characters with the figure beside each bar.

import { blocks } from "./bars.ts"
import { benches, machine } from "./parse.ts"

export const chart = (): string => {
  const m = machine()
  const all = benches()
  return `<figure class="panel out bars chart">
<figcaption class="panel-head"><span class="label path"><b>$</b> bun bench/run.ts --langs moxy,c,rust,zig --runs 21 --page</span><span class="label">time vs C, lower is better</span></figcaption>
<div class="bar-rows">
${all
  .map(
    (b) => `<div class="bar-group"><p class="bar-title label"><a href="#${b.name}">${b.name}</a></p>
${b.rows
  .map(
    (r) => `<p class="bar-row${r.lang === "Moxy" ? " mine" : ""}"><span class="bar-name">${r.lang}</span><span class="bar" aria-hidden="true">${blocks(r.time)}</span><span class="bar-value">${r.time.toFixed(2)}x<span class="visually-hidden"> the time of C</span></span></p>`,
  )
  .join("\n")}</div>`,
  )
  .join("\n")}
</div>
<p class="panel-foot">The hairline is C (1.0x). ${m.CPU}, ${m.OS}, ${m.date}. The machine was under load (${m["load when run"].replace(/^.*load averages: /, "load averages ")}), so the ratios are the useful part.</p>
</figure>`
}
