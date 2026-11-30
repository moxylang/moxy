// Terminal colors (the SGR codes the compiler's diagnostics use) to HTML.

const escape = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")

const colors: Record<string, string> = {
  "31": "red",
  "32": "green",
  "33": "yellow",
  "34": "blue",
  "35": "magenta",
  "36": "cyan",
}

const classes = (codes: string[]): string[] => {
  let bold = false
  let color = ""
  for (const c of codes) {
    if (c === "0" || c === "") {
      bold = false
      color = ""
    } else if (c === "1") bold = true
    else if (colors[c]) color = colors[c]
  }
  return [bold ? "bold" : "", color].filter(Boolean)
}

export const ansihtml = (text: string): string => {
  let out = ""
  let open = false
  for (const part of text.split(/(\x1b\[[0-9;]*m)/)) {
    const sgr = part.match(/^\x1b\[([0-9;]*)m$/)
    if (!sgr) {
      out += escape(part)
      continue
    }
    if (open) out += "</span>"
    const cls = classes(sgr[1].split(";"))
    open = cls.length > 0
    if (open) out += `<span class="${cls.join(" ")}">`
  }
  return open ? `${out}</span>` : out
}
