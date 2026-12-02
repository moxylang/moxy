// Four things that are true of every Moxy program, each with where it's documented.

import { version } from "../config.ts"

const facts: [string, string, string][] = [
  ["Output", "One C11 file per <code>.mxy</code> file, runtime included. Your C compiler and flags build it, so sanitizers, cross-compilers and <code>-Werror</code> carry over.", "/docs/guide/adoption.html#how-the-pieces-fit"],
  ["Debugging", "The C carries <code>#line</code> directives: C compiler errors, breakpoints and stepping point at your <code>.mxy</code> lines.", "/docs/guide/adoption.html#how-the-pieces-fit"],
  ["Self-hosted", "The compiler is written in Moxy. It turns its own source into C in about 90&nbsp;ms on an M1 Max, and <code>make</code> bootstraps it from that C.", "/benchmarks/#selfcompile-moxy-only"],
  ["Status", `${version}, before 1.0: a release can still change anything, and the changelog says what did.`, "/docs/stability.html"],
]

export const factStrip = (): string => `<section class="facts" aria-label="Facts">
<div class="wrap"><dl>
${facts.map(([k, v, href]) => `<div><dt class="label">${k}</dt><dd>${v} <a href="${href}">Source</a></dd></div>`).join("\n")}
</dl></div>
</section>`
