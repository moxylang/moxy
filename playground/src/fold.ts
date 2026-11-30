// Collapse the embedded runtime in generated C to one line, so the C for the
// program itself is on screen. The runtime runs from the first
// "/* moxy runtime:" comment to the "/* directives */" section codegen writes
// after it; anything else is left as is.

export const foldruntime = (c: string): string => {
  const start = c.indexOf("/* moxy runtime:")
  if (start < 0) return c
  const end = c.indexOf("\n/* directives */\n", start)
  if (end < 0) return c
  const lines = c.slice(start, end).split("\n").length
  return `${c.slice(0, start)}/* … moxy runtime, ${lines} lines (included in "copy C") … */\n${c.slice(end)}`
}
