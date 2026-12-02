// Rewrites the links inside a markdown page: other pages go to their URL on
// this site, files in the repository go to GitHub, everything else is kept.

import { existsSync, statSync } from "node:fs"
import { join, posix } from "node:path"
import { ghBlob, ghTree, repoRoot } from "../config.ts"
import { outPath, url } from "./paths.ts"

export const linker = (known: Set<string>, src: string) => (href: string): string => {
  if (/^[a-z][a-z0-9+.-]*:/i.test(href) || href.startsWith("#") || href.startsWith("//")) return href
  const [path, hash] = href.split("#")
  const target = posix.normalize(posix.join(posix.dirname(src), decodeURI(path)))
  const frag = hash ? `#${hash}` : ""
  if (known.has(target)) return url(outPath(target)) + frag
  const abs = join(repoRoot, target)
  if (existsSync(abs)) {
    const readme = posix.join(target, "README.md")
    if (statSync(abs).isDirectory()) return known.has(readme) ? url(outPath(readme)) + frag : ghTree + target
    return ghBlob + target
  }
  console.warn(`  warning: ${src}: link target not found: ${href}`)
  return href
}
