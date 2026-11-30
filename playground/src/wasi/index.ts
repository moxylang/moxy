// A small wasi_snapshot_preview1 host: argv, environment, an in-memory file
// tree preopened at "/", captured stdout and stderr, and proc_exit. It covers
// what a C program built with wasi-libc needs to read files and print.

import { allrights, errno, filetype, oflags, preopentype, whence } from "./abi"
import { type Dir, type File, type Node, lookup, parent, tree } from "./fs"

export type RunOptions = {
  args: string[]
  env?: Record<string, string>
  files?: Record<string, string | Uint8Array>
  // report stdout and stderr as terminals, so isatty() is true
  tty?: boolean
}

export type RunResult = {
  code: number
  stdout: Uint8Array
  stderr: Uint8Array
}

type Handle =
  | { kind: "out"; chunks: Uint8Array[] }
  | { kind: "in" }
  | { kind: "file"; node: File; pos: number }
  | { kind: "dir"; node: Dir; preopen?: string }

// proc_exit unwinds the wasm stack by throwing this
type Exit = { exit: number }
const isexit = (e: unknown): e is Exit => typeof e === "object" && e !== null && "exit" in e

const encoder = new TextEncoder()
const decoder = new TextDecoder()

const seekrights = (1n << 2n) | (1n << 5n)

const concat = (chunks: Uint8Array[]): Uint8Array => {
  const out = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0))
  let at = 0
  for (const c of chunks) {
    out.set(c, at)
    at += c.length
  }
  return out
}

const strings = (list: string[]) => list.map((s) => encoder.encode(`${s}\0`))

export const run = (module: WebAssembly.Module, opts: RunOptions): RunResult => {
  const root = tree(opts.files ?? {})
  const stdout: Uint8Array[] = []
  const stderr: Uint8Array[] = []
  const fds = new Map<number, Handle>([
    [0, { kind: "in" }],
    [1, { kind: "out", chunks: stdout }],
    [2, { kind: "out", chunks: stderr }],
    [3, { kind: "dir", node: root, preopen: "/" }],
  ])
  let nextfd = 4
  const argv = strings(opts.args)
  const envp = strings(Object.entries(opts.env ?? {}).map(([k, v]) => `${k}=${v}`))

  let memory: WebAssembly.Memory | undefined
  const view = () => new DataView(memory!.buffer)
  const bytes = () => new Uint8Array(memory!.buffer)
  const text = (ptr: number, len: number) => decoder.decode(bytes().slice(ptr, ptr + len))

  const iovecs = (ptr: number, count: number): [number, number][] => {
    const v = view()
    return Array.from({ length: count }, (_, i) => [
      v.getUint32(ptr + i * 8, true),
      v.getUint32(ptr + i * 8 + 4, true),
    ])
  }

  const putlist = (list: Uint8Array[], ptrs: number, buf: number) => {
    const v = view()
    let at = buf
    list.forEach((s, i) => {
      v.setUint32(ptrs + i * 4, at, true)
      bytes().set(s, at)
      at += s.length
    })
    return errno.success
  }

  const putsizes = (list: Uint8Array[], count: number, size: number) => {
    view().setUint32(count, list.length, true)
    view().setUint32(size, list.reduce((n, s) => n + s.length, 0), true)
    return errno.success
  }

  const dirof = (fd: number): Dir | undefined => {
    const h = fds.get(fd)
    return h && h.kind === "dir" ? h.node : undefined
  }

  const filestat = (ptr: number, node: Node, ino: number) => {
    const v = view()
    bytes().fill(0, ptr, ptr + 64)
    v.setBigUint64(ptr + 8, BigInt(ino), true)
    v.setUint8(ptr + 16, node.kind === "dir" ? filetype.directory : filetype.regular)
    v.setBigUint64(ptr + 24, 1n, true)
    v.setBigUint64(ptr + 32, BigInt(node.kind === "file" ? node.data.length : 0), true)
  }

  const writefile = (h: Extract<Handle, { kind: "file" }>, data: Uint8Array) => {
    const end = h.pos + data.length
    if (end > h.node.data.length) {
      const grown = new Uint8Array(end)
      grown.set(h.node.data)
      h.node.data = grown
    }
    h.node.data.set(data, h.pos)
    h.pos = end
  }

  const wasi = {
    args_sizes_get: (count: number, size: number) => putsizes(argv, count, size),
    args_get: (ptrs: number, buf: number) => putlist(argv, ptrs, buf),
    environ_sizes_get: (count: number, size: number) => putsizes(envp, count, size),
    environ_get: (ptrs: number, buf: number) => putlist(envp, ptrs, buf),

    fd_prestat_get: (fd: number, ptr: number) => {
      const h = fds.get(fd)
      if (!h || h.kind !== "dir" || !h.preopen) return errno.badf
      view().setUint8(ptr, preopentype.dir)
      view().setUint32(ptr + 4, encoder.encode(h.preopen).length, true)
      return errno.success
    },

    fd_prestat_dir_name: (fd: number, ptr: number, len: number) => {
      const h = fds.get(fd)
      if (!h || h.kind !== "dir" || !h.preopen) return errno.badf
      bytes().set(encoder.encode(h.preopen).slice(0, len), ptr)
      return errno.success
    },

    fd_fdstat_get: (fd: number, ptr: number) => {
      const h = fds.get(fd)
      if (!h) return errno.badf
      const v = view()
      const term = h.kind === "in" || h.kind === "out"
      const type = h.kind === "dir" ? filetype.directory : term ? filetype.chardevice : filetype.regular
      const rights = term && opts.tty ? allrights & ~seekrights : allrights
      bytes().fill(0, ptr, ptr + 24)
      v.setUint8(ptr, type)
      v.setBigUint64(ptr + 8, rights, true)
      v.setBigUint64(ptr + 16, allrights, true)
      return errno.success
    },

    fd_fdstat_set_flags: () => errno.success,

    fd_close: (fd: number) => {
      if (!fds.has(fd) || fd < 3) return errno.badf
      fds.delete(fd)
      return errno.success
    },

    fd_write: (fd: number, iovs: number, count: number, written: number) => {
      const h = fds.get(fd)
      if (!h) return errno.badf
      let total = 0
      for (const [ptr, len] of iovecs(iovs, count)) {
        const data = bytes().slice(ptr, ptr + len)
        if (h.kind === "out") h.chunks.push(data)
        else if (h.kind === "file") writefile(h, data)
        else return errno.badf
        total += len
      }
      view().setUint32(written, total, true)
      return errno.success
    },

    fd_read: (fd: number, iovs: number, count: number, read: number) => {
      const h = fds.get(fd)
      if (!h) return errno.badf
      if (h.kind === "dir") return errno.isdir
      let total = 0
      if (h.kind === "file") {
        for (const [ptr, len] of iovecs(iovs, count)) {
          const chunk = h.node.data.subarray(h.pos, h.pos + len)
          bytes().set(chunk, ptr)
          h.pos += chunk.length
          total += chunk.length
          if (chunk.length < len) break
        }
      } else if (h.kind !== "in") return errno.badf
      view().setUint32(read, total, true)
      return errno.success
    },

    fd_seek: (fd: number, offset: bigint, from: number, out: number) => {
      const h = fds.get(fd)
      if (!h) return errno.badf
      if (h.kind !== "file") return errno.spipe
      const base = from === whence.set ? 0 : from === whence.cur ? h.pos : h.node.data.length
      const pos = base + Number(offset)
      if (pos < 0) return errno.inval
      h.pos = pos
      view().setBigUint64(out, BigInt(pos), true)
      return errno.success
    },

    path_filestat_get: (fd: number, _flags: number, path: number, len: number, out: number) => {
      const d = dirof(fd)
      if (!d) return errno.badf
      const node = lookup(d, text(path, len))
      if (!node) return errno.noent
      filestat(out, node, 1)
      return errno.success
    },

    path_readlink: (fd: number, path: number, len: number) => {
      const d = dirof(fd)
      if (!d) return errno.badf
      // nothing in the tree is a symlink
      return lookup(d, text(path, len)) ? errno.inval : errno.noent
    },

    path_open: (
      fd: number,
      _dirflags: number,
      path: number,
      len: number,
      flags: number,
      _rights: bigint,
      _inherit: bigint,
      _fdflags: number,
      out: number,
    ) => {
      const d = dirof(fd)
      if (!d) return errno.badf
      const name = text(path, len)
      let node = lookup(d, name)
      if (node && flags & oflags.creat && flags & oflags.excl) return errno.exist
      if (!node) {
        if (!(flags & oflags.creat)) return errno.noent
        const at = parent(d, name)
        if (!at) return errno.noent
        node = { kind: "file", data: new Uint8Array(0) }
        at[0].entries.set(at[1], node)
      }
      if (flags & oflags.directory && node.kind !== "dir") return errno.notdir
      if (node.kind === "file" && flags & oflags.trunc) node.data = new Uint8Array(0)
      const handle: Handle = node.kind === "dir" ? { kind: "dir", node } : { kind: "file", node, pos: 0 }
      fds.set(nextfd, handle)
      view().setUint32(out, nextfd++, true)
      return errno.success
    },

    proc_exit: (code: number) => {
      throw { exit: code } satisfies Exit
    },
  }

  // anything else the program imports fails cleanly instead of at link time
  const fallback = new Proxy(wasi as Record<string, unknown>, {
    get: (target, key: string) => target[key] ?? (() => errno.nosys),
  })

  const instance = new WebAssembly.Instance(module, { wasi_snapshot_preview1: fallback as WebAssembly.ModuleImports })
  memory = instance.exports.memory as WebAssembly.Memory
  let code = 0
  try {
    ;(instance.exports._start as () => void)()
  } catch (e) {
    if (!isexit(e)) throw e
    code = e.exit
  }
  return { code, stdout: concat(stdout), stderr: concat(stderr) }
}
