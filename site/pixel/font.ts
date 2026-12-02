// The wordmark's letters, 5 pixels wide on a 7 row grid: x-height on rows
// 0 to 4, descenders on 5 and 6. "#" is ink, "@" is the accent.

export const glyphs: Record<string, string[]> = {
  m: ["##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#", ".....", "....."],
  o: [".###.", "#...#", "#...#", "#...#", ".###.", ".....", "....."],
  x: ["#...#", ".#.#.", "..#..", ".#.#.", "#...#", ".....", "....."],
  y: ["#...#", "#...#", "#...#", "#..##", ".##.#", "....#", ".###."],
  // the cursor that ends the wordmark
  _: ["@@@", "@@@", "@@@", "@@@", "@@@", "...", "..."],
}

// one bitmap for a word: glyphs side by side with a one pixel gap
export const bitmap = (word: string): string[] => {
  const rows = Array.from({ length: 7 }, () => "")
  ;[...word].forEach((ch, i) => {
    const g = glyphs[ch]
    rows.forEach((_, r) => (rows[r] += (i ? "." : "") + g[r]))
  })
  return rows
}
