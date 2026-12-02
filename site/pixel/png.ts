// A minimal PNG encoder: an indexed-colour image, one byte per pixel, no
// filtering. Enough for pixel art a few dozen pixels across.

import { deflateSync } from "node:zlib"

export type Rgba = [number, number, number, number]

const table = new Uint32Array(256).map((_, n) => {
  let c = n
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1
  return c >>> 0
})

const crc = (bytes: Uint8Array): number => {
  let c = 0xffffffff
  for (const b of bytes) c = table[(c ^ b) & 0xff] ^ (c >>> 8)
  return (c ^ 0xffffffff) >>> 0
}

const chunk = (type: string, data: Uint8Array): Uint8Array => {
  const out = new Uint8Array(12 + data.length)
  const view = new DataView(out.buffer)
  view.setUint32(0, data.length)
  out.set(new TextEncoder().encode(type), 4)
  out.set(data, 8)
  view.setUint32(8 + data.length, crc(out.subarray(4, 8 + data.length)))
  return out
}

// pixels[y][x] is an index into palette
export const png = (pixels: number[][], palette: Rgba[]): Uint8Array => {
  const h = pixels.length
  const w = pixels[0].length
  const head = new Uint8Array(13)
  const hv = new DataView(head.buffer)
  hv.setUint32(0, w)
  hv.setUint32(4, h)
  head.set([8, 3, 0, 0, 0], 8)
  const plte = new Uint8Array(palette.flatMap(([r, g, b]) => [r, g, b]))
  const trns = new Uint8Array(palette.map((c) => c[3]))
  const raw = new Uint8Array(h * (w + 1))
  pixels.forEach((row, y) => raw.set([0, ...row], y * (w + 1)))
  const parts = [
    new Uint8Array([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk("IHDR", head),
    chunk("PLTE", plte),
    chunk("tRNS", trns),
    chunk("IDAT", deflateSync(raw)),
    chunk("IEND", new Uint8Array()),
  ]
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0))
  parts.reduce((at, p) => (out.set(p, at), at + p.length), 0)
  return out
}
