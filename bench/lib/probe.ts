// What a running process holds: resident memory, open descriptors, threads,
// and `mem`, the memory a soak judges. Linux reads /proc; macOS asks the
// kernel for the process's resident size and footprint, and ps and lsof for
// the rest.
//
// On macOS resident memory overstates what a program holds: when malloc
// frees a small region's pages it marks them reusable, and they stay
// resident, and counted, until the system needs them. The footprint leaves
// those out (it is what Activity Monitor shows and what memory limits use),
// so `mem` is the footprint there and VmRSS on Linux.

import { dlopen, FFIType, ptr } from "bun:ffi";
import { readdirSync, readFileSync } from "node:fs";

export type Probe = { rss: number; mem: number; fds: number; threads: number };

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
    const rss = field("VmRSS") * 1024;
    return { rss, mem: rss, threads: field("Threads"), fds: readdirSync(`/proc/${pid}/fd`).length };
  } catch {
    return null;
  }
};

// proc_pid_rusage(pid, RUSAGE_INFO_V0): resident_size and phys_footprint are
// the 7th and 8th 64-bit fields after the 16-byte uuid
const usage = (() => {
  let call: ((pid: number) => { rss: number; mem: number } | null) | null = null;
  return (pid: number) => {
    if (!call) {
      const lib = dlopen("/usr/lib/libSystem.B.dylib", {
        proc_pid_rusage: { args: [FFIType.i32, FFIType.i32, FFIType.ptr], returns: FFIType.i32 },
      });
      const buf = new BigUint64Array(32);
      call = (p: number) =>
        lib.symbols.proc_pid_rusage(p, 0, ptr(buf)) === 0 ? { rss: Number(buf[8]), mem: Number(buf[9]) } : null;
    }
    return call(pid);
  };
})();

const mac = async (pid: number): Promise<Probe | null> => {
  const u = usage(pid);
  if (!u) return null;
  // one line per thread after the header
  const threads = (await text(["ps", "-M", "-p", String(pid)])).trim().split("\n").length - 1;
  // numbered descriptors only, not cwd, txt and mapped files
  const fds = (await text(["lsof", "-n", "-P", "-p", String(pid)]))
    .split("\n")
    .filter((l) => /^\S+\s+\d+\s+\S+\s+\d+[rwu]/.test(l)).length;
  return { ...u, threads, fds };
};

export const probe = (pid: number): Promise<Probe | null> =>
  process.platform === "linux" ? Promise.resolve(linux(pid)) : mac(pid);
