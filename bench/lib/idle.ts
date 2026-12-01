// What a program holds once it has started and gone quiet: it is run, its
// first line of output awaited, then after a pause it is probed and killed.

import { probe, type Probe } from "./probe";

export const idle = async (cmd: string[], settleMs = 1000): Promise<Probe> => {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "inherit" });
  try {
    const reader = p.stdout.getReader();
    const ready = reader.read();
    const late = Bun.sleep(30000).then(() => null);
    if (!(await Promise.race([ready, late]))) throw new Error(`${cmd[0]} printed nothing in 30 s`);
    await Bun.sleep(settleMs);
    const s = await probe(p.pid);
    if (!s) throw new Error(`${cmd[0]} exited before it could be measured`);
    return s;
  } finally {
    p.kill();
    await p.exited;
  }
};
