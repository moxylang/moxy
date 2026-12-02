// The files every page links to, written once under /assets/ with a content
// hash in the name, so they can be cached forever.

import { readFileSync } from "node:fs"
import { join } from "node:path"
import { here } from "../config.ts"
import { favicon, wordmark } from "../pixel/index.ts"
import { write } from "../util/write.ts"
import { minify } from "./css.ts"

export type Assets = {
  css: string
  site: string
  search: string
  favicon: string
  wordmarkDark: string
  wordmarkLight: string
}

// written under /assets/name.<hash>.ext; returns the URL
export const put = (name: string, ext: string, data: string | Uint8Array): string => {
  const hash = new Bun.CryptoHasher("sha256").update(data).digest("hex").slice(0, 10)
  const path = `/assets/${name}.${hash}.${ext}`
  write(path, data)
  return path
}

// order matters: tokens first, page styles last
const sheets = ["tokens", "base", "chrome", "code", "home", "docs", "bench", "play"]

export const bundle = async (entry: string): Promise<string> => {
  const built = await Bun.build({ entrypoints: [entry], target: "browser", minify: true })
  if (!built.success) throw new AggregateError(built.logs, `bundling ${entry} failed`)
  return built.outputs[0].text()
}

export const buildAssets = async (): Promise<Assets> => ({
  css: put("style", "css", minify(sheets.map((s) => readFileSync(join(here, "style", `${s}.css`), "utf8")).join("\n"))),
  site: put("site", "js", await bundle(join(here, "client", "site.ts"))),
  search: put("search", "js", await bundle(join(here, "client", "search.ts"))),
  favicon: put("favicon", "png", favicon),
  wordmarkDark: put("wordmark", "png", wordmark.dark),
  wordmarkLight: put("wordmarklight", "png", wordmark.light),
})
