// An in-memory file tree: enough of a file system for the compiler to read
// its sources and resolve includes.

export type File = { kind: "file"; data: Uint8Array }
export type Dir = { kind: "dir"; entries: Map<string, Node> }
export type Node = File | Dir

const encoder = new TextEncoder()

export const dir = (): Dir => ({ kind: "dir", entries: new Map() })

export const parts = (path: string): string[] =>
  path.split("/").filter((p) => p !== "" && p !== ".")

// walk from `from`; ".." stops at the root it started from
export const lookup = (from: Dir, path: string): Node | undefined => {
  const stack: Dir[] = [from]
  let node: Node = from
  for (const part of parts(path)) {
    if (node.kind !== "dir") return undefined
    if (part === "..") {
      if (stack.length > 1) stack.pop()
      node = stack[stack.length - 1]
      continue
    }
    const next = node.entries.get(part)
    if (!next) return undefined
    if (next.kind === "dir") stack.push(next)
    node = next
  }
  return node
}

export const parent = (from: Dir, path: string): [Dir, string] | undefined => {
  const ps = parts(path)
  const name = ps.pop()
  if (!name || name === "..") return undefined
  const node = lookup(from, ps.join("/"))
  return node && node.kind === "dir" ? [node, name] : undefined
}

export const write = (root: Dir, path: string, contents: string | Uint8Array): void => {
  const ps = parts(path)
  const name = ps.pop()
  if (!name) throw new Error(`bad path: ${path}`)
  let d = root
  for (const part of ps) {
    let next = d.entries.get(part)
    if (!next) {
      next = dir()
      d.entries.set(part, next)
    }
    if (next.kind !== "dir") throw new Error(`not a directory: ${part} in ${path}`)
    d = next
  }
  const data = typeof contents === "string" ? encoder.encode(contents) : contents
  d.entries.set(name, { kind: "file", data })
}

export const tree = (files: Record<string, string | Uint8Array>): Dir => {
  const root = dir()
  for (const [path, contents] of Object.entries(files)) write(root, path, contents)
  return root
}
