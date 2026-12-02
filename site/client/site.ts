// Everything the static pages do in the browser: the theme switch, the
// example tabs on the home page, and the path on the 404 page. Without this script the pages still read
// fine: dark theme, every example shown.

const root = document.documentElement

// 1) theme: dark unless the reader picked light; the choice is remembered
const toggle = document.querySelector<HTMLButtonElement>("[data-theme-toggle]")
if (toggle) {
  const show = () => {
    const light = root.dataset.theme === "light"
    toggle.textContent = light ? "Dark" : "Light"
    toggle.setAttribute("aria-label", light ? "Switch to the dark theme" : "Switch to the light theme")
  }
  toggle.hidden = false
  show()
  toggle.addEventListener("click", () => {
    const next = root.dataset.theme === "light" ? "dark" : "light"
    root.dataset.theme = next
    try {
      localStorage.setItem("theme", next)
    } catch {}
    show()
  })
}

// 2) tabs: [data-tabs] holds a tablist and panels; arrow keys move between tabs
for (const box of document.querySelectorAll<HTMLElement>("[data-tabs]")) {
  const tabs = [...box.querySelectorAll<HTMLButtonElement>("[role=tab]")]
  const panels = tabs.map((t) => document.getElementById(t.getAttribute("aria-controls") ?? "")!)
  const select = (i: number, focus: boolean) => {
    tabs.forEach((t, k) => {
      t.setAttribute("aria-selected", String(k === i))
      t.tabIndex = k === i ? 0 : -1
      panels[k].hidden = k !== i
    })
    if (focus) tabs[i].focus()
  }
  box.classList.add("tabbed")
  tabs.forEach((t, i) => {
    t.addEventListener("click", () => select(i, false))
    t.addEventListener("keydown", (e) => {
      const n = tabs.length
      const to = { ArrowRight: i + 1, ArrowLeft: i - 1 + n, Home: 0, End: n - 1 }[e.key]
      if (to === undefined) return
      e.preventDefault()
      select(to % n, true)
    })
  })
  select(0, false)
}

// 3) the 404 page names the address that was asked for
const asked = document.querySelector("[data-path]")
if (asked) asked.textContent = location.pathname
