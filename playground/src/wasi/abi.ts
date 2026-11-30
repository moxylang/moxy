// wasi_snapshot_preview1 numbers used by the shim

export const errno = {
  success: 0,
  badf: 8,
  exist: 20,
  inval: 28,
  io: 29,
  isdir: 31,
  noent: 44,
  nosys: 52,
  notdir: 54,
  notsup: 58,
  spipe: 70,
} as const

export const filetype = {
  chardevice: 2,
  directory: 3,
  regular: 4,
} as const

export const oflags = {
  creat: 1,
  directory: 2,
  excl: 4,
  trunc: 8,
} as const

export const whence = {
  set: 0,
  cur: 1,
  end: 2,
} as const

export const preopentype = {
  dir: 0,
} as const

export const allrights = 0xffffffffffffffffn
