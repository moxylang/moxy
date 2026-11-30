// Run a command under /usr/bin/time and report wall milliseconds and peak RSS.

import { mkdirSync } from "node:fs";
import { dirname } from "node:path";

const mac = process.platform === "darwin";

export type Sample = { ms: number; rss: number; stdout: string; code: number };

export const median = (xs: number[]): number => {
  const s = [...xs].sort((a, b) => a - b);
  const m = s.length >> 1;
  return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2;
};

// bytes
const parseRss = (err: string): number => {
  if (mac) {
    const m = err.match(/(\d+)\s+maximum resident set size/);
    return m ? Number(m[1]) : 0;
  }
  const m = err.match(/Maximum resident set size \(kbytes\):\s*(\d+)/);
  return m ? Number(m[1]) * 1024 : 0;
};

export const once = async (cmd: string[]): Promise<Sample> => {
  const wrap = ["/usr/bin/time", mac ? "-l" : "-v", ...cmd];
  const t0 = performance.now();
  const p = Bun.spawn(wrap, { stdout: "pipe", stderr: "pipe" });
  const [stdout, stderr, code] = await Promise.all([
    new Response(p.stdout).text(),
    new Response(p.stderr).text(),
    p.exited,
  ]);
  const ms = performance.now() - t0;
  return { ms, rss: parseRss(stderr), stdout, code };
};

export type Timing = { ms: number; rss: number; stdout: string };

// One unmeasured warm-up run, then `runs` measured ones. Median of each.
export const measure = async (cmd: string[], runs: number): Promise<Timing> => {
  const warm = await once(cmd);
  if (warm.code !== 0) throw new Error(`${cmd.join(" ")} exited ${warm.code}`);
  const times: number[] = [];
  const rss: number[] = [];
  for (let i = 0; i < runs; i++) {
    const s = await once(cmd);
    if (s.code !== 0) throw new Error(`${cmd.join(" ")} exited ${s.code}`);
    times.push(s.ms);
    rss.push(s.rss);
  }
  return { ms: median(times), rss: median(rss), stdout: warm.stdout };
};

export const build = async (cmd: string[], out: string | null): Promise<void> => {
  if (out) mkdirSync(dirname(out), { recursive: true });
  const p = Bun.spawn(cmd, { stdout: "inherit", stderr: "inherit" });
  if ((await p.exited) !== 0) throw new Error(`build failed: ${cmd.join(" ")}`);
};
