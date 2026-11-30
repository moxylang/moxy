// The editor's source in the URL fragment, so a link reproduces the program.

const encoder = new TextEncoder()
const decoder = new TextDecoder("utf-8", { fatal: true })

export const pack = (source: string): string => {
  let bin = ""
  for (const b of encoder.encode(source)) bin += String.fromCharCode(b)
  return btoa(bin).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "")
}

export const unpack = (hash: string): string | undefined => {
  try {
    const bin = atob(hash.replace(/-/g, "+").replace(/_/g, "/"))
    return decoder.decode(Uint8Array.from(bin, (c) => c.charCodeAt(0)))
  } catch {
    return undefined
  }
}
