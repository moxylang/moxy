// Writes a page under the output directory, creating folders as needed.

import { mkdirSync, writeFileSync } from "node:fs"
import { dirname, join } from "node:path"
import { outDir } from "../config.ts"

export const write = (path: string, data: string | Uint8Array): void => {
  const file = join(outDir, path)
  mkdirSync(dirname(file), { recursive: true })
  writeFileSync(file, data)
}
