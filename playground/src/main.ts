// The page: an editor on the left, the generated C on the right, compiled on
// every edit by the wasm build of the compiler.

import { ansihtml } from "./ansi"
import { type Emit, emit } from "./compiler"
import { examples, neighbors } from "./examples"
import { foldruntime } from "./fold"
import { pack, unpack } from "./share"

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T

const editor = $<HTMLTextAreaElement>("source")
const output = $<HTMLElement>("c")
const diagnostics = $<HTMLElement>("diagnostics")
const status = $<HTMLElement>("status")
const picker = $<HTMLSelectElement>("example")
const lines = $<HTMLInputElement>("lines")
const copy = $<HTMLButtonElement>("copy")
const runtime = $<HTMLInputElement>("runtime")

let generated = ""

const kb = (n: number) => (n < 1024 ? `${n} B` : `${(n / 1024).toFixed(1)} KB`)

// the page can name a fingerprinted copy (<html data-wasm="...">); next to the page otherwise
const wasm = document.documentElement.dataset.wasm ?? "moxy.wasm"

const load = async (): Promise<WebAssembly.Module> => {
  const res = fetch(wasm)
  try {
    return await WebAssembly.compileStreaming(res)
  } catch {
    // servers that don't send application/wasm
    const again = await fetch(wasm)
    if (!again.ok) throw new Error(`${wasm}: HTTP ${again.status}`)
    return WebAssembly.compile(await again.arrayBuffer())
  }
}

const render = (r: Emit, ms: number) => {
  const errors = (r.diagnostics.match(/^(\x1b\[[0-9;]*m)*error/gm) ?? []).length
  diagnostics.innerHTML = ansihtml(r.diagnostics)
  diagnostics.hidden = r.diagnostics === ""
  output.classList.toggle("stale", !r.ok)
  if (r.ok) {
    generated = r.c
    output.textContent = runtime.checked ? r.c : foldruntime(r.c)
    status.textContent = `${kb(new TextEncoder().encode(r.c).length)} of C in ${ms.toFixed(1)} ms`
    status.className = "ok"
  } else {
    status.textContent = errors === 1 ? "1 error" : errors > 1 ? `${errors} errors` : "failed"
    status.className = "fail"
  }
}

const crashed = (e: unknown) => {
  diagnostics.hidden = false
  diagnostics.textContent = `the compiler crashed: ${e instanceof Error ? e.message : String(e)}`
  status.textContent = "crashed"
  status.className = "fail"
}

const start = (module: WebAssembly.Module) => {
  let timer = 0

  const compile = () => {
    const t = performance.now()
    try {
      const r = emit(module, "main.mxy", editor.value, { files: neighbors, lines: lines.checked, color: true })
      render(r, performance.now() - t)
    } catch (e) {
      crashed(e)
    }
    history.replaceState(null, "", `#${pack(editor.value)}`)
  }

  const soon = () => {
    clearTimeout(timer)
    timer = window.setTimeout(compile, 120)
  }

  for (const ex of examples) picker.add(new Option(ex.name, ex.name))
  const shared = location.hash.length > 1 ? unpack(location.hash.slice(1)) : undefined
  if (shared !== undefined) picker.add(new Option("shared link", ""), 0)
  picker.value = shared !== undefined ? "" : examples[0].name
  editor.value = shared ?? examples[0].source

  picker.addEventListener("change", () => {
    const ex = examples.find((e) => e.name === picker.value)
    if (!ex) return
    editor.value = ex.source
    compile()
  })
  editor.addEventListener("input", soon)
  lines.addEventListener("change", compile)
  runtime.addEventListener("change", compile)

  editor.addEventListener("keydown", (e) => {
    if (e.key !== "Tab" || e.shiftKey || e.metaKey || e.ctrlKey) return
    e.preventDefault()
    const { selectionStart: a, selectionEnd: b } = editor
    editor.setRangeText("    ", a, b, "end")
    soon()
  })

  const label = copy.textContent
  copy.addEventListener("click", async () => {
    await navigator.clipboard.writeText(generated)
    copy.textContent = "copied"
    setTimeout(() => (copy.textContent = label), 1200)
  })

  editor.disabled = false
  compile()
}

load().then(start, (e) => {
  status.textContent = "could not load the compiler"
  status.className = "fail"
  diagnostics.hidden = false
  diagnostics.textContent = String(e)
})
