// The offline search index: one entry per page and per h2/h3, with the first
// words of the section, written as JSON and fetched the first time the search
// box is used.

export type Entry = { p: string; h: string; u: string; x: string }

const text = (html: string) =>
  html
    .replace(/<pre[\s\S]*?<\/pre>/g, " ")
    .replace(/<[^>]+>/g, " ")
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">")
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&amp;/g, "&")
    .replace(/\s+/g, " ")
    .trim()

const snippet = (s: string) => (s.length > 140 ? s.slice(0, 140).replace(/\s\S*$/, "") + "…" : s)

export const entries = (page: string, href: string, html: string): Entry[] => {
  const parts = html.split(/(?=<h[123] id=")/)
  return parts.flatMap((part) => {
    const m = part.match(/^<h([123]) id="([^"]+)">([\s\S]*?)<\/h\1>/)
    if (!m) return []
    const rest = text(part.slice(m[0].length))
    const h = text(m[3])
    return [{ p: page, h: m[1] === "1" ? page : h, u: m[1] === "1" ? href : `${href}#${m[2]}`, x: snippet(rest) }]
  })
}
