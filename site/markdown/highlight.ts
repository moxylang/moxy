// A small highlighter for C and Moxy. It tokenizes with one regex per class
// and wraps tokens in <span class="t-...">. It does not parse.

const esc = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")

const cKeywords = new Set(
  `auto break case const continue default do else enum extern for goto if inline register restrict return
   sizeof static struct switch typedef union volatile while _Alignas _Alignof _Atomic _Noreturn _Static_assert`.split(/\s+/),
)

const mxyKeywords = new Set(
  `match in defer namespace using ref weak unowned strong async await fn map impl interface dyn self Self where
   gate actor spawn parallel shared lock chan select test static`.split(/\s+/),
)

const types = new Set(
  `void char short int long float double signed unsigned bool string size_t ssize_t int8_t int16_t int32_t
   int64_t uint8_t uint16_t uint32_t uint64_t uintptr_t intptr_t FILE Result Future
   i8 i16 i32 i64 u8 u16 u32 u64 isize usize f32 f64 mxy_str mxy_list mxy_map mxy_fn mxy_buf mxy_gate`.split(/\s+/),
)

const literals = new Set(["true", "false", "null", "NULL", "Ok", "Err", "Some", "None"])

const token = new RegExp(
  [
    "(?<comment>//[^\\n]*|/\\*[\\s\\S]*?\\*/)",
    "(?<pre>^[ \\t]*#[ \\t]*[a-z]+[^\\n]*)",
    '(?<string>"(?:\\\\.|[^"\\\\\\n])*"|\'(?:\\\\.|[^\'\\\\\\n])+\')',
    "(?<number>\\b(?:0[xX][0-9a-fA-F]+|\\d+\\.?\\d*(?:[eE][+-]?\\d+)?)[uUlLfF]*\\b)",
    "(?<word>[A-Za-z_][A-Za-z0-9_]*)",
  ].join("|"),
  "gm",
)

export function highlightC(code: string): string {
  let out = ""
  let last = 0
  for (const m of code.matchAll(token)) {
    const at = m.index ?? 0
    out += esc(code.slice(last, at))
    last = at + m[0].length
    const g = m.groups ?? {}
    const text = esc(m[0])
    if (g.comment !== undefined) out += `<span class="t-c">${text}</span>`
    else if (g.pre !== undefined) out += `<span class="t-p">${text}</span>`
    else if (g.string !== undefined) out += `<span class="t-s">${text}</span>`
    else if (g.number !== undefined) out += `<span class="t-n">${text}</span>`
    else {
      const w = m[0]
      if (cKeywords.has(w) || mxyKeywords.has(w)) out += `<span class="t-k">${text}</span>`
      else if (types.has(w)) out += `<span class="t-t">${text}</span>`
      else if (literals.has(w)) out += `<span class="t-l">${text}</span>`
      else out += text
    }
  }
  return out + esc(code.slice(last))
}

// shell and yaml only get comments and strings, which is all they need here
const plain = /(?<comment>#[^\n]*)|(?<string>"(?:\\.|[^"\\\n])*"|'[^'\n]*')/g

export function highlightPlain(code: string): string {
  let out = ""
  let last = 0
  for (const m of code.matchAll(plain)) {
    const at = m.index ?? 0
    out += esc(code.slice(last, at))
    last = at + m[0].length
    out += `<span class="${m.groups?.comment !== undefined ? "t-c" : "t-s"}">${esc(m[0])}</span>`
  }
  return out + esc(code.slice(last))
}

// unified diffs: each line keeps the C highlighting, marked added or removed
export function highlightDiff(code: string): string {
  return code
    .split("\n")
    .map((line) => {
      if (line.startsWith("+++") || line.startsWith("---") || line.startsWith("@@")) return `<span class="t-h">${esc(line)}</span>`
      if (line.startsWith("+")) return `<span class="d-add">+${highlightC(line.slice(1))}</span>`
      if (line.startsWith("-")) return `<span class="d-del">-${highlightC(line.slice(1))}</span>`
      return highlightC(line)
    })
    .join("\n")
}

export function highlight(lang: string, code: string): string {
  const l = lang.toLowerCase()
  if (l === "diff") return highlightDiff(code)
  if (["c", "mxy", "moxy", "h", "cpp"].includes(l)) return highlightC(code)
  if (["sh", "bash", "yaml", "yml", "make", "makefile", "cmake", "meson", "toml"].includes(l)) return highlightPlain(code)
  return esc(code)
}
