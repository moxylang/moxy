// Builds the static site into dist/ (or the directory given):
//   bun run build.ts [outdir]
// Needs the compiler (build/moxy, or $MOXY) for the C shown on the home page,
// and the playground's wasm build (build/playground/moxy.wasm, or $MOXY_WASM).

import { readdirSync, rmSync, statSync } from "node:fs"
import { join, relative } from "node:path"
import { buildAssets } from "./assets/index.ts"
import { outDir } from "./config.ts"
import { buildDocs } from "./docs/index.ts"
import { buildHome } from "./home/index.ts"
import { buildNotFound } from "./notfound/index.ts"
import { buildPlayground } from "./playground/index.ts"
import { write } from "./util/write.ts"

rmSync(outDir, { recursive: true, force: true })

const assets = await buildAssets()
buildHome(assets)
const docs = buildDocs(assets)
const wasm = await buildPlayground(assets)
buildNotFound(assets)
write("robots.txt", "User-agent: *\nAllow: /\n")

const size = (dir: string): number =>
  readdirSync(dir).reduce((n, f) => {
    const p = join(dir, f)
    return n + (statSync(p).isDirectory() ? size(p) : statSync(p).size)
  }, 0)

console.log(
  `built ${docs.pages + 3} pages into ${relative(process.cwd(), outDir) || "."}: ${(size(outDir) / 1024).toFixed(1)} KiB` +
    (wasm ? "" : " (no playground compiler)"),
)
if (!wasm && process.env.REQUIRE_WASM) process.exit(1)
