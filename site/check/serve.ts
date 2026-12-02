// Serves dist/ on 127.0.0.1 the way the production Caddy block does: clean
// directory URLs, 404.html for anything missing, wasm with its own type.
//   bun run check/serve.ts [port]

import { existsSync, statSync } from "node:fs"
import { join, normalize } from "node:path"

const root = join(import.meta.dir, "..", "dist")
const port = Number(process.argv[2] ?? 4173)

const find = (path: string): string | undefined => {
  const p = normalize(join(root, decodeURIComponent(path)))
  if (!p.startsWith(root)) return undefined
  for (const c of [p, join(p, "index.html"), `${p}.html`]) if (existsSync(c) && statSync(c).isFile()) return c
}

export const server = (at = port) =>
  Bun.serve({
    hostname: "127.0.0.1",
    port: at,
    fetch(req) {
      const path = new URL(req.url).pathname
      // a directory without its slash redirects, as Caddy's file_server does
      const dir = normalize(join(root, decodeURIComponent(path)))
      if (!path.endsWith("/") && existsSync(dir) && statSync(dir).isDirectory()) {
        return Response.redirect(path + "/", 308)
      }
      const file = find(path)
      if (!file) return new Response(Bun.file(join(root, "404.html")), { status: 404, headers: { "content-type": "text/html; charset=utf-8" } })
      const type = file.endsWith(".wasm") ? { "content-type": "application/wasm" } : {}
      return new Response(Bun.file(file), { headers: type })
    },
  })

if (import.meta.main) {
  const s = server()
  console.log(`serving ${root} at http://127.0.0.1:${s.port}/`)
}
