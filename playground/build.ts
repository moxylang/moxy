// Bundles the page into dist/: main.js, index.html, style.css and the
// compiler's wasm build (`make playground` passes its path).
//
//   bun run build.ts [path/to/moxy.wasm]

import { copyFile, mkdir, rm } from "node:fs/promises"
import { join } from "node:path"

const here = import.meta.dir
const dist = join(here, "dist")
const wasm = process.argv[2] ?? join(here, "..", "build", "playground", "moxy.wasm")

if (!(await Bun.file(wasm).exists())) {
  console.error(`no compiler at ${wasm}; run \`make playground\` from the repository root`)
  process.exit(1)
}

await rm(dist, { recursive: true, force: true })
await mkdir(dist, { recursive: true })

const built = await Bun.build({
  entrypoints: [join(here, "src", "main.ts")],
  outdir: dist,
  target: "browser",
  minify: true,
  naming: "main.js",
})
if (!built.success) {
  for (const log of built.logs) console.error(log)
  process.exit(1)
}

await copyFile(join(here, "index.html"), join(dist, "index.html"))
await copyFile(join(here, "style.css"), join(dist, "style.css"))
await copyFile(wasm, join(dist, "moxy.wasm"))

for (const name of ["index.html", "style.css", "main.js", "moxy.wasm"]) {
  const size = Bun.file(join(dist, name)).size
  console.log(`  ${name.padEnd(11)} ${(size / 1024).toFixed(1).padStart(7)} KB`)
}
