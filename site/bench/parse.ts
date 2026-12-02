// The numbers on docs/benchmarks.md, read back out of its tables so the
// charts can't drift from the page they summarize.

import { readFileSync } from "node:fs"
import { join } from "node:path"
import { repoRoot } from "../config.ts"

export type Row = { lang: string; ms: number; time: number; rss: number; mem: number }
export type Bench = { name: string; blurb: string; rows: Row[] }

export const source = (): string => readFileSync(join(repoRoot, "docs", "benchmarks.md"), "utf8")

const num = (s: string) => parseFloat(s.replace(/[x,]/g, ""))

export const benches = (md = source()): Bench[] =>
  md
    .split(/^### /m)
    .slice(1)
    .map((part) => {
      const [title, ...rest] = part.split("\n")
      const body = rest.join("\n")
      const rows = [...body.matchAll(/^\| (C|Moxy|Rust|Zig) \| ([\d.]+) \| ([\d.]+)x \| ([\d.]+) \| ([\d.]+)x \|$/gm)].map((m) => ({
        lang: m[1],
        ms: num(m[2]),
        time: num(m[3]),
        rss: num(m[4]),
        mem: num(m[5]),
      }))
      const blurb = body.trim().split("\n\n")[0]
      return { name: title.trim(), blurb, rows }
    })
    .filter((b) => b.rows.length > 0)

// the machine table, as label -> value
export const machine = (md = source()): Record<string, string> => {
  const table = md.split("## Machine")[1]?.split("##")[0] ?? ""
  return Object.fromEntries([...table.matchAll(/^\| ([a-zA-Z ]+) \| (.+) \|$/gm)].map((m) => [m[1].trim(), m[2].replace(/`/g, "").trim()]))
}
