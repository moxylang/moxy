// The page's helpers: diagnostics colors and share links.

import { expect, test } from "bun:test"
import { ansihtml } from "../src/ansi"
import { foldruntime } from "../src/fold"
import { pack, unpack } from "../src/share"

test("ansi colors become spans, text is escaped", () => {
  expect(ansihtml("\x1b[1;31merror\x1b[0m\x1b[1m: a < b\x1b[0m\n")).toBe(
    '<span class="bold red">error</span><span class="bold">: a &lt; b</span>\n',
  )
})

test("share links round-trip unicode source", () => {
  const src = 'string s = "héllo → \\(1 + 2)";\n'
  expect(unpack(pack(src))).toBe(src)
  expect(pack(src)).not.toMatch(/[+/=]/)
})

test("a broken share link is ignored", () => {
  expect(unpack("%%%")).toBeUndefined()
})

test("the runtime folds to one line and the rest is kept", () => {
  const c = "/* generated */\n/* moxy runtime: core */\nint a;\nint b;\n\n/* directives */\n\n/* program */\nint main(void) {}\n"
  expect(foldruntime(c)).toBe(
    '/* generated */\n/* … moxy runtime, 4 lines (included in "copy C") … */\n\n/* directives */\n\n/* program */\nint main(void) {}\n',
  )
  expect(foldruntime("int x;\n")).toBe("int x;\n")
})
