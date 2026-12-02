// Crawls the built site from / and checks that every internal link and
// fragment resolves and every asset loads. External links are listed, not
// fetched (the build makes no network requests, and neither does this).
//   bun run check/links.ts

import { server } from "./serve.ts"

const s = server(0)
const base = `http://127.0.0.1:${s.port}`

type Page = { status: number; ids: Set<string>; links: string[] }
const pages = new Map<string, Promise<Page>>()
const external = new Set<string>()
const broken: string[] = []

const load = (path: string): Promise<Page> => {
  if (!pages.has(path))
    pages.set(
      path,
      (async () => {
        const r = await fetch(base + path)
        const type = r.headers.get("content-type") ?? ""
        if (!type.includes("text/html")) {
          await r.arrayBuffer()
          return { status: r.status, ids: new Set<string>(), links: [] }
        }
        const html = await r.text()
        const ids = new Set([...html.matchAll(/\sid="([^"]+)"/g)].map((m) => m[1]))
        const links = [...html.matchAll(/\s(?:href|src|data-wasm)="([^"]+)"/g)].map((m) => m[1].replace(/&amp;/g, "&"))
        return { status: r.status, ids, links }
      })(),
    )
  return pages.get(path)!
}

const queue = ["/", "/404.html", "/docs/search.json", "/robots.txt"]
const seen = new Set<string>(queue)

while (queue.length) {
  const from = queue.shift()!
  const page = await load(from)
  if (page.status !== 200 && from !== "/404.html") broken.push(`${from}: HTTP ${page.status}`)
  for (const link of page.links) {
    if (/^(https?:)?\/\//.test(link)) {
      external.add(link)
      continue
    }
    if (/^(mailto|data):/.test(link)) continue
    const u = new URL(link, base + from)
    const target = await load(u.pathname)
    if (target.status !== 200) broken.push(`${from} -> ${link}: HTTP ${target.status}`)
    else if (u.hash && !target.ids.has(decodeURIComponent(u.hash.slice(1)))) broken.push(`${from} -> ${link}: no #${u.hash.slice(1)}`)
    if (!seen.has(u.pathname)) {
      seen.add(u.pathname)
      queue.push(u.pathname)
    }
  }
}

s.stop()
const hosts = new Map<string, number>()
for (const e of external) {
  const h = new URL(e, base).host
  hosts.set(h, (hosts.get(h) ?? 0) + 1)
}
console.log(`${pages.size} URLs checked, ${external.size} external links (not fetched): ${[...hosts].map(([h, n]) => `${h} ${n}`).join(", ")}`)
if (broken.length) {
  console.log(`${broken.length} broken:\n  ${[...new Set(broken)].join("\n  ")}`)
  process.exit(1)
}
console.log("no broken links")
