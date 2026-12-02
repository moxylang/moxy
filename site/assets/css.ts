// Comment and whitespace removal: the stylesheet is hand-written and small,
// so this is all the minifying it needs.

export const minify = (css: string): string =>
  css
    .replace(/\/\*[\s\S]*?\*\//g, "")
    .replace(/\s+/g, " ")
    .replace(/\s*([{};,>])\s*/g, "$1")
    .replace(/;}/g, "}")
    .trim()
