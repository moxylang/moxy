// Docs search, entirely in the browser: the index (/docs/search.json) is
// fetched the first time the box gets focus, then matched on every keystroke.
// Every word typed must appear in the heading, page title or snippet;
// heading matches rank first.

type Entry = { p: string; h: string; u: string; x: string }

const form = document.querySelector<HTMLFormElement>("[data-search]")
if (form) {
  const input = form.querySelector("input")!
  const list = form.querySelector<HTMLUListElement>(".search-results")!
  const status = form.querySelector<HTMLElement>(".search-status")!
  let index: Entry[] | undefined
  let loading: Promise<void> | undefined

  const load = () =>
    (loading ??= fetch("/docs/search.json")
      .then((r) => {
        if (!r.ok) throw new Error(String(r.status))
        return r.json()
      })
      .then((data: Entry[]) => {
        index = data
      })
      .catch(() => {
        status.textContent = "The search index didn't load. Reload the page to try again."
      }))

  const esc = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")

  const score = (e: Entry, words: string[]): number => {
    const h = e.h.toLowerCase()
    const all = `${h} ${e.p.toLowerCase()} ${e.x.toLowerCase()}`
    if (!words.every((w) => all.includes(w))) return 0
    return words.reduce((n, w) => n + (h.startsWith(w) ? 4 : h.includes(w) ? 2 : 1), 0)
  }

  const show = () => {
    const q = input.value.trim().toLowerCase()
    if (!q) {
      list.hidden = true
      status.textContent = ""
      return
    }
    if (!index) {
      status.textContent = "Loading the index…"
      load().then(show)
      return
    }
    const words = q.split(/\s+/)
    const hits = index
      .map((e) => ({ e, s: score(e, words) }))
      .filter((r) => r.s > 0)
      .sort((a, b) => b.s - a.s)
      .slice(0, 12)
    list.innerHTML = hits
      .map(({ e }) => `<li><a href="${e.u}"><span class="hit-h">${esc(e.h)}</span>${e.h !== e.p ? `<span class="hit-p">${esc(e.p)}</span>` : ""}<span class="hit-x">${esc(e.x)}</span></a></li>`)
      .join("")
    list.hidden = hits.length === 0
    status.textContent = hits.length ? `${hits.length === 12 ? "First 12" : hits.length} results` : `Nothing matches “${input.value.trim()}”.`
  }

  form.hidden = false
  input.addEventListener("focus", load, { once: true })
  input.addEventListener("input", show)
  form.addEventListener("submit", (e) => {
    e.preventDefault()
    list.querySelector("a")?.click()
  })
  input.addEventListener("keydown", (e) => {
    if (e.key === "Escape") {
      input.value = ""
      show()
    }
    if (e.key === "ArrowDown") {
      e.preventDefault()
      list.querySelector("a")?.focus()
    }
  })
  list.addEventListener("keydown", (e) => {
    const links = [...list.querySelectorAll("a")]
    const i = links.indexOf(document.activeElement as HTMLAnchorElement)
    if (e.key === "ArrowDown") links[i + 1]?.focus()
    else if (e.key === "ArrowUp") (links[i - 1] ?? input).focus()
    else if (e.key === "Escape") input.focus()
    else return
    e.preventDefault()
  })
}
