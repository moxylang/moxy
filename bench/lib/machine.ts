// What the numbers ran on: hardware, OS, load and the exact toolchain versions.

export type Machine = {
  model: string;
  cpu: string;
  cores: string;
  ram: string;
  os: string;
  load: string;
  date: string;
  tools: Record<string, string>;
};

const sh = async (cmd: string[]): Promise<string> => {
  try {
    const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe" });
    const [out, err] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]);
    await p.exited;
    return (out || err).trim().split("\n")[0];
  } catch {
    return "not installed";
  }
};

const sysctl = (k: string) => sh(["sysctl", "-n", k]);

export const machine = async (): Promise<Machine> => {
  const mac = process.platform === "darwin";
  const gib = (b: string) => `${Math.round(Number(b) / 2 ** 30)} GB`;
  const load = (await sh(["uptime"])).replace(/^.*up /, "up ");
  const tools = {
    moxy: await sh(["./build/moxy", "--version"]),
    cc: await sh(["cc", "--version"]),
    rustc: await sh(["rustc", "--version"]),
    zig: "zig " + (await sh(["zig", "version"])),
  };
  if (mac) {
    return {
      model: await sysctl("hw.model"),
      cpu: await sysctl("machdep.cpu.brand_string"),
      cores: await sysctl("hw.ncpu"),
      ram: gib(await sysctl("hw.memsize")),
      os: `macOS ${await sh(["sw_vers", "-productVersion"])}`,
      load,
      date: new Date().toISOString().slice(0, 10),
      tools,
    };
  }
  const cpu = (await sh(["sh", "-c", "grep -m1 'model name' /proc/cpuinfo | cut -d: -f2"])).trim();
  return {
    model: await sh(["cat", "/sys/devices/virtual/dmi/id/product_name"]),
    cpu,
    cores: await sh(["nproc"]),
    ram: gib(String(Number(await sh(["sh", "-c", "awk '/MemTotal/ {print $2}' /proc/meminfo"])) * 1024)),
    os: await sh(["uname", "-sr"]),
    load,
    date: new Date().toISOString().slice(0, 10),
    tools,
  };
};
