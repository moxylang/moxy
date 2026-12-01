// Bytes on disk under a directory, and where Moxy keeps its per-user cache
// (src/cli/cache/root.mxy).

import { lstatSync, readdirSync } from "node:fs";
import { homedir } from "node:os";
import { join } from "node:path";

export const du = (dir: string): number => {
  let total = 0;
  let names: string[];
  try {
    names = readdirSync(dir);
  } catch {
    return 0;
  }
  for (const n of names) {
    const p = join(dir, n);
    const st = lstatSync(p);
    total += st.isDirectory() ? du(p) : st.blocks * 512;
  }
  return total;
};

export const cacheRoot = (): string =>
  process.env.MOXY_CACHE || join(process.env.XDG_CACHE_HOME || join(homedir(), ".cache"), "moxy");
