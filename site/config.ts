// Where things are, and the few facts every page shares.

import { existsSync, readFileSync } from "node:fs"
import { join, resolve } from "node:path"

export const here = import.meta.dir
export const repoRoot = resolve(here, "..")
export const outDir = resolve(process.argv[2] ?? join(here, "dist"))

export const site = "Moxy"
export const domain = "moxy.codes"
export const origin = `https://${domain}`
export const repo = "moxylang/moxy"
export const github = `https://github.com/${repo}`
export const ghBlob = `${github}/blob/main/`
export const ghTree = `${github}/tree/main/`

export const version = readFileSync(join(repoRoot, "VERSION"), "utf8").trim()

// the compiler that writes the C shown on the home page: $MOXY, then a source build
export const moxy = (): string => {
  const found = [process.env.MOXY, join(repoRoot, "build", "moxy")].find((p) => p && existsSync(p))
  if (!found) throw new Error("no compiler: run `make` at the repository root, or set MOXY=/path/to/moxy")
  return found
}

// the playground's wasm build (`make build/playground/moxy.wasm`)
export const wasm = process.env.MOXY_WASM ?? join(repoRoot, "build", "playground", "moxy.wasm")
