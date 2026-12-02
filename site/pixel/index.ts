// The pixel wordmark (one PNG per theme) and the favicon, drawn from the
// letters in font.ts. Shown with image-rendering: pixelated, so a 27x9 image
// scales up without blurring.

import { bitmap } from "./font.ts"
import { png, type Rgba } from "./png.ts"

const clear: Rgba = [0, 0, 0, 0]
const hex = (h: string): Rgba => [1, 3, 5].map((i) => parseInt(h.slice(i, i + 2), 16)).concat(255) as Rgba

const draw = (rows: string[], ink: string, accent: string): Uint8Array =>
  png(
    rows.map((r) => [...r].map((c) => (c === "#" ? 1 : c === "@" ? 2 : 0))),
    [clear, hex(ink), hex(accent)],
  )

// scales a bitmap by whole pixels and pads it to a square, for the favicon
const square = (rows: string[], size: number, pad: number): string[] => {
  const w = rows[0].length
  const k = Math.floor((size - 2 * pad) / Math.max(w, rows.length))
  const left = Math.floor((size - w * k) / 2)
  const top = Math.floor((size - rows.length * k) / 2)
  return Array.from({ length: size }, (_, y) =>
    Array.from({ length: size }, (_, x) => {
      const r = rows[Math.floor((y - top) / k)]
      const c = r?.[Math.floor((x - left) / k)]
      return y >= top && x >= left && c ? c : "."
    }).join(""),
  )
}

export const wordmark = {
  dark: draw(bitmap("moxy_"), "#e2e8f3", "#ffb14e"),
  light: draw(bitmap("moxy_"), "#1a1f2b", "#9a4d00"),
}

// "m" and the cursor in amber on the dark ground, so it reads on any tab bar
export const favicon = (() => {
  const rows = square(bitmap("m_").map((r) => r.slice(0, 9)), 32, 3)
  return png(
    rows.map((r) => [...r].map((c) => (c === "#" ? 1 : c === "@" ? 2 : 3))),
    [clear, hex("#e2e8f3"), hex("#ffb14e"), hex("#0b0f18")],
  )
})()
