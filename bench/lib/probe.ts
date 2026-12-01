// What a running process holds: resident memory, open descriptors, threads.
// Linux reads /proc; macOS asks ps and lsof.

import { readdirSync, readFileSync } from "node:fs";

export type Probe = { rss: number; fds: number; threads: number };

const text = async (cmd: string[]): Promise<string> => {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "ignore" });
  const out = await new Response(p.stdout).text();
  await p.exited;
  return out;
};

const linux = (pid: number): Probe | null => {
  try {
    const status = readFileSync(`/proc/${pid}/status`, "utf8");
    const field = (k: string) => Number(status.match(new RegExp(`^${k}:\\s*(\\d+)`, "m"))?.[1] ?? -1);
    return { rss: field("VmRSS") * 1024, threads: field("Threads"), fds: readdirSync(`/proc/${pid}/fd`).length };
  } catch {
    return null;
  }
};

const mac = async (pid: number): Promise<Probe | null> => {
  const rss = Number((await text(["ps", "-o", "rss=", "-p", String(pid)])).trim());
  if (!rss) return null;
  // one line per thread after the header
  const threads = (await text(["ps", "-M", "-p", String(pid)])).trim().split("\n").length - 1;
  // numbered descriptors only, not cwd, txt and mapped files
  const fds = (await text(["lsof", "-n", "-P", "-p", String(pid)]))
    .split("\n")
    .filter((l) => /^\S+\s+\d+\s+\S+\s+\d+[rwu]/.test(l)).length;
  return { rss: rss * 1024, threads, fds };
};

export const probe = (pid: number): Promise<Probe | null> =>
  process.platform === "linux" ? Promise.resolve(linux(pid)) : mac(pid);
