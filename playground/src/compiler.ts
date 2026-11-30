// Moxy source -> C, by running the compiler's wasm build on an in-memory tree.

import { run } from "./wasi"

export type Emit = {
  ok: boolean
  c: string
  diagnostics: string
}

export type EmitOptions = {
  // other files next to the entry, by path relative to it ("math.mxy")
  files?: Record<string, string>
  lines?: boolean
  color?: boolean
}

const workdir = "/work"
const decoder = new TextDecoder()

export const emit = (module: WebAssembly.Module, entry: string, source: string, opts: EmitOptions = {}): Emit => {
  const files: Record<string, string> = { [`${workdir}/${entry}`]: source }
  for (const [path, text] of Object.entries(opts.files ?? {})) files[`${workdir}/${path}`] = text
  const args = ["moxy", "-C", workdir, ...(opts.lines === false ? ["--no-lines"] : []), entry]
  const r = run(module, { args, files, tty: opts.color ?? false })
  return {
    ok: r.code === 0,
    c: decoder.decode(r.stdout),
    diagnostics: decoder.decode(r.stderr),
  }
}
