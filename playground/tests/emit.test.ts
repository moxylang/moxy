// The wasm compiler, run through the playground's WASI host, must produce
// exactly what the native build/moxy emits: same C, same diagnostics, same
// exit status. Needs `make playground` (for build/playground/moxy.wasm).

import { describe, expect, test } from "bun:test"
import { Glob } from "bun"
import { dirname, join } from "node:path"
import { run } from "../src/wasi"

const repo = join(import.meta.dir, "..", "..")
const wasm = join(repo, "build", "playground", "moxy.wasm")
const native = join(repo, "build", "moxy")
const decoder = new TextDecoder()

const module = new WebAssembly.Module(await Bun.file(wasm).arrayBuffer())

// every .mxy under tests/ and examples/, at its repo-relative path, so
// relative includes resolve the same way they do on disk
const sources = [...new Glob("{tests,examples}/**/*.mxy").scanSync(repo)].sort()
const files: Record<string, string> = {}
for (const path of sources) files[`/work/${path}`] = await Bun.file(join(repo, path)).text()
// the directories whose moxy.yaml turns the cycle collector on: the native
// compiler reads it, the wasm one (no goose) is told with --cycles
const cycled = new Set<string>()
for (const path of new Glob("{tests,examples}/**/moxy.yaml").scanSync(repo))
  if (/^\s*cycles:\s*true\b/m.test(await Bun.file(join(repo, path)).text())) cycled.add(dirname(path))

const viawasm = (path: string, extra: string[] = []) => {
  const r = run(module, { args: ["moxy", "-C", "/work", ...extra, path], files })
  return { code: r.code, out: decoder.decode(r.stdout), err: decoder.decode(r.stderr) }
}

const vianative = (path: string, extra: string[] = []) => {
  const r = Bun.spawnSync([native, "emit", ...extra, path], { cwd: repo, env: { ...process.env, NO_COLOR: "1" } })
  return { code: r.exitCode, out: r.stdout.toString(), err: r.stderr.toString() }
}

describe("wasm compiler", () => {
  test("examples/features.mxy matches build/moxy emit", () => {
    const w = viawasm("examples/features.mxy")
    const n = vianative("examples/features.mxy")
    expect(w.code).toBe(0)
    expect(w.err).toBe("")
    expect(w.out.length).toBeGreaterThan(0)
    expect(w.out).toBe(n.out)
  })

  test("--no-lines matches", () => {
    expect(viawasm("examples/features.mxy", ["--no-lines"]).out).toBe(vianative("examples/features.mxy", ["--no-lines"]).out)
  })

  test("the compiler's own source reproduces build/moxy.c", async () => {
    const tree: Record<string, string> = {}
    for (const path of new Glob("src/**/*.mxy").scanSync(repo)) tree[`/work/${path}`] = await Bun.file(join(repo, path)).text()
    const r = run(module, { args: ["moxy", "-C", "/work", "src/main.mxy"], files: tree })
    expect(r.code).toBe(0)
    expect(decoder.decode(r.stdout)).toBe(await Bun.file(join(repo, "build", "moxy.c")).text())
  })

  test.each(sources)("%s", (path) => {
    const w = viawasm(path, cycled.has(dirname(path)) ? ["--cycles"] : [])
    const n = vianative(path)
    expect(w.err).toBe(n.err)
    expect(w.code).toBe(n.code)
    expect(w.out).toBe(n.out)
  })
})
