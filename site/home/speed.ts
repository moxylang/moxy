// Speed against C, straight from docs/benchmarks.md, with its caveats.

import { blocks } from "../bench/bars.ts"
import { benches, machine } from "../bench/parse.ts"

export const speed = (): string => {
  const m = machine()
  const rows = benches().map((b) => ({ name: b.name, moxy: b.rows.find((r) => r.lang === "Moxy")! }))
  return `<section class="speed" aria-labelledby="speed-title">
<div class="wrap">
<div class="speed-grid">
<div class="speed-text">
<h2 id="speed-title">Slower than C, by this much</h2>
<p>Five programs written the same way in C, Moxy, Rust and Zig. Moxy is slower than C on all five and slower than Rust and Zig on four. The gap is about 1.4x where the work is allocation or arithmetic, and 2x to 2.5x where it is strings and containers: Moxy has no borrowed string view yet, so splitting text allocates every word.</p>
<p>Median of 21 runs on an ${m.CPU.split(",")[0]}, wall clock including start-up. The machine was shared with other builds (load average 13 to 17 on 10 cores), so read the ratios, not the milliseconds.</p>
<p><a href="/benchmarks/">All four languages, memory, and the reasons for each gap</a></p>
</div>
<figure class="panel out bars">
<figcaption class="panel-head"><span class="label path"><b>$</b> bun bench/run.ts --langs moxy,c,rust,zig --runs 21</span><span class="label">time vs C</span></figcaption>
<div class="bar-rows">
${rows
  .map(
    (r) => `<p class="bar-row"><span class="bar-name">${r.name}</span><span class="bar" aria-hidden="true">${blocks(r.moxy.time)}</span><span class="bar-value">${r.moxy.time.toFixed(2)}x<span class="visually-hidden"> the time of C</span></span></p>`,
  )
  .join("\n")}
</div>
<p class="panel-foot">The hairline is C (1.0x). moxy --release, cc -O2, ${m.date}. Peak memory vs C: ${rows.map((r) => `${r.name} ${r.moxy.mem.toFixed(2)}x`).join(", ")}.</p>
</figure>
</div>
</div>
</section>`
}
