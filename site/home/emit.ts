// Runs the compiler on the home page's samples and cuts the generated C down
// to what the sample's own code became. Nothing here is hand-written C: the
// excerpt is a filter over `moxy emit --no-lines`, and the note says what was
// left out and how many lines it was.

import { readFileSync } from "node:fs"
import { join } from "node:path"
import { moxy } from "../config.ts"

export type Sample = {
  name: string // shapes, for samples/shapes.mxy
  source: string // the sample without main()
  c: string // the excerpt of the generated C
  total: number // lines in the full generated C
  left: string // what the excerpt leaves out
}

const dir = join(import.meta.dir, "samples")

// the generated C's sections, by the comment codegen writes before each
const sections = (c: string): Map<string, string> => {
  const out = new Map<string, string>()
  const marks = [...c.matchAll(/^\/\* (directives|string literals|types|helpers|declarations|program) \*\/$/gm)]
  marks.forEach((m, i) => out.set(m[1], c.slice(m.index! + m[0].length, marks[i + 1]?.index ?? c.length).trim()))
  out.set("runtime", c.slice(0, marks[0]?.index ?? 0))
  return out
}

// top-level C definitions in a section, each with its first line
const definitions = (text: string): string[] =>
  text.split(/\n(?=\S)/).reduce<string[]>((acc, line) => {
    // a definition starts at column 0; continuation lines (indented or "}") join the previous one
    if (acc.length && (/^[}\s]/.test(line) || /^\s*$/.test(line))) acc[acc.length - 1] += "\n" + line
    else acc.push(line)
    return acc
  }, [])

const lines = (s: string) => (s ? s.split("\n").length : 0)

const isMain = (d: string) => /^(static int __mxy_main\(void\)|int main\(int argc)/.test(d)

export const emit = (name: string): Sample => {
  const path = join(dir, `${name}.mxy`)
  const full = Bun.spawnSync([moxy(), "emit", "--no-lines", path], { cwd: dir })
  if (full.exitCode !== 0) throw new Error(`moxy emit ${name}.mxy failed:\n${full.stderr}`)
  const c = full.stdout.toString()
  const s = sections(c)

  const types = s.get("types") ?? ""
  const decls = definitions(s.get("declarations") ?? "").filter((d) => !isMain(d) && !/;\s*$/.test(d.split("\n")[0]) || /^struct /.test(d))
  const program = definitions(s.get("program") ?? "").filter((d) => !isMain(d))
  const shown = [types, ...decls, ...program].map((x) => x.trim()).filter(Boolean).join("\n\n")

  const runtime = lines(s.get("runtime") ?? "")
  const helpers = lines(s.get("helpers") ?? "")
  const left = [
    `${runtime.toLocaleString("en-US")} lines of embedded runtime`,
    helpers ? `${helpers} lines of generated helpers` : "",
    "string literals, prototypes and main()",
  ].filter(Boolean)

  const src = readFileSync(path, "utf8").split(/\nint main\(/)[0].trimEnd()
  return { name, source: src, c: shown, total: lines(c), left: left.join(", ") }
}
