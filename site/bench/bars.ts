// Ratios drawn as runs of block characters, eighths included, so a bar is
// text: it scales with the font and needs no image. The figure itself is
// always printed next to it; the blocks are hidden from screen readers.

const eighths = ["", "▏", "▎", "▍", "▌", "▋", "▊", "▉"]

// `per` blocks for a ratio of 1.0
export const blocks = (ratio: number, per = 10): string => {
  const n = Math.round(ratio * per * 8)
  return "█".repeat(Math.floor(n / 8)) + eighths[n % 8]
}
