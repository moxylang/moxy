// Soak runs: the workloads in bench/soak/ for minutes or hours, sampled from
// outside, failing when memory, descriptors, threads or task stacks keep
// growing after warm-up. From the repository root:
//
//   bun bench/soak.ts                         every workload at once, 2 minutes
//   bun bench/soak.ts --minutes 240           four hours
//   bun bench/soak.ts --minutes 30 --only http,actors --every 10
//   bun bench/soak.ts --judge run/http.csv    judge samples taken elsewhere
//
// Writes build/soak/<name>.csv (seconds, rss, mem, fds, threads, stacks) for
// graphs. Memory is judged by `mem`: the footprint on macOS, where resident
// memory also counts pages malloc has freed and marked reusable, which stay
// resident until the system wants them; VmRSS on Linux (bench/lib/probe.ts).
// A series is flat when the rise of its least-squares line across the run,
// and the drift between its first and last quarters, both stay within
// tolerance: 2 MB or 5% of the median for memory, 2 for descriptors and
// threads, 16 or 10% for task stacks, or twice the series' noise when that
// is larger. The first fifth of the run (at least a minute) is warm-up and
// not judged. Short runs are smoke tests; leaks show over an hour or more.

import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import { build } from "./lib/measure";
import { probe } from "./lib/probe";
import { trend, type Trend } from "./lib/trend";

const root = join(dirname(import.meta.path), "..");
process.chdir(root);

const args = process.argv.slice(2);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};

const workloads = ["http", "actors", "chans"];
const minutes = Number(value("--minutes", "2"));
const every = Number(value("--every", "5"));
const only = value("--only", workloads.join(",")).split(",").filter(Boolean);

type Row = { t: number; rss: number; mem: number; fds: number; threads: number; stacks: number };

const median = (xs: number[]) => [...xs].sort((a, b) => a - b)[xs.length >> 1] ?? 0;

const soak = async (name: string): Promise<{ name: string; rows: Row[]; code: number; log: string }> => {
  const bin = `build/soak/${name}`;
  await build(["./build/moxy", "build", "--release", `bench/soak/${name}.mxy`, "-o", bin], bin);
  const seconds = Math.ceil(minutes * 60);
  const p = Bun.spawn([bin, String(seconds)], { stdout: "pipe", stderr: "pipe" });
  let stacks = -1;
  let log = "";
  const reader = (async () => {
    const dec = new TextDecoder();
    for await (const chunk of p.stdout) {
      const s = dec.decode(chunk);
      log += s;
      const m = [...s.matchAll(/stacks=(-?\d+)/g)].pop();
      if (m) stacks = Number(m[1]);
    }
  })();
  const err = new Response(p.stderr).text();
  const rows: Row[] = [];
  const t0 = performance.now();
  // the workload ends itself; this is the backstop
  const kill = setTimeout(() => p.kill(), (seconds + 120) * 1000);
  let done = false;
  p.exited.then(() => (done = true));
  while (!done) {
    const s = await probe(p.pid);
    if (s && !done) rows.push({ t: (performance.now() - t0) / 1000, ...s, stacks });
    await Promise.race([Bun.sleep(every * 1000), p.exited]);
  }
  clearTimeout(kill);
  await reader;
  const code = await p.exited;
  log += await err;
  return { name, rows, code, log };
};

const judge = (rows: Row[]) => {
  const skip = Math.max(60, rows.length ? rows[rows.length - 1].t / 5 : 0);
  const kept = rows.filter((r) => r.t >= skip);
  const ts = kept.map((r) => r.t);
  const memory = (xs: number[]) => trend(ts, xs, Math.max(2 << 20, median(xs) * 0.05));
  const stacks = kept.map((r) => r.stacks);
  return {
    count: kept.length,
    mem: memory(kept.map((r) => r.mem)),
    rss: kept.some((r) => r.rss !== r.mem) ? memory(kept.map((r) => r.rss)) : null,
    fds: trend(ts, kept.map((r) => r.fds), 2),
    threads: trend(ts, kept.map((r) => r.threads), 2),
    stacks: stacks.every((s) => s >= 0) ? trend(ts, stacks, Math.max(16, median(stacks) * 0.1)) : null,
  };
};

const mb = (b: number) => `${(b / 2 ** 20).toFixed(1)} MB`;
const line = (what: string, t: Trend, fmt: (n: number) => string) =>
  `  ${what.padEnd(8)} ${fmt(t.start).padStart(10)} -> ${fmt(t.end).padStart(10)}  min ${fmt(t.min)}, max ${fmt(t.max)}, ` +
  `slope ${fmt(t.perHour)}/h, rise ${fmt(t.growth)}, drift ${fmt(t.drift)}, noise ${fmt(t.noise)}  ${t.flat ? "flat" : "GROWING"}`;

// prints the verdict on one run's samples; false when something grew
const verdict = (rows: Row[]): boolean => {
  const j = judge(rows);
  if (j.count < 4) {
    console.log("  too few samples after warm-up to judge");
    return true;
  }
  console.log(line("mem", j.mem, mb));
  // reported, not judged: on macOS it includes the allocator's reusable pages
  if (j.rss) console.log(line("rss", j.rss, mb).replace(/(flat|GROWING)$/, "(not judged)"));
  console.log(line("fds", j.fds, (n) => n.toFixed(1)));
  console.log(line("threads", j.threads, (n) => n.toFixed(1)));
  if (j.stacks) console.log(line("stacks", j.stacks, (n) => n.toFixed(0)));
  return [j.mem, j.fds, j.threads, j.stacks].every((t) => !t || t.flat);
};

// by the header's names; files without a mem column judge rss
const csvRows = (path: string): Row[] => {
  const [head, ...lines] = readFileSync(path, "utf8").trim().split("\n");
  const names = head.split(",");
  return lines.map((l) => {
    const v = l.split(",").map(Number);
    const at = (k: string) => (names.includes(k) ? v[names.indexOf(k)] : NaN);
    const rss = at("rss");
    const mem = at("mem");
    return { t: at("t"), rss, mem: Number.isNaN(mem) ? rss : mem, fds: at("fds"), threads: at("threads"), stacks: at("stacks") };
  });
};

const main = async (): Promise<number> => {
  let failed = 0;
  const judging = value("--judge", "").split(",").filter(Boolean);
  if (judging.length) {
    for (const path of judging) {
      const rows = csvRows(path);
      console.log(`\n${basename(path, ".csv")}: ${rows.length} samples over ${(rows[rows.length - 1]?.t / 60).toFixed(0)} min (${path})`);
      if (!verdict(rows)) failed++;
    }
    return failed ? 1 : 0;
  }
  mkdirSync("build/soak", { recursive: true });
  console.log(`soak: ${only.join(", ")} for ${minutes} min, sampled every ${every} s`);
  const results = await Promise.all(only.map(soak));
  for (const r of results) {
    const csv = [
      "t,rss,mem,fds,threads,stacks",
      ...r.rows.map((x) => `${x.t.toFixed(1)},${x.rss},${x.mem},${x.fds},${x.threads},${x.stacks}`),
    ];
    writeFileSync(`build/soak/${r.name}.csv`, csv.join("\n") + "\n");
    const tail = r.log.trim().split("\n").filter((l) => l.startsWith("soak done") || !l.startsWith("soak")).slice(-5);
    console.log(`\n${r.name}: exit ${r.code}, ${r.rows.length} samples (build/soak/${r.name}.csv)`);
    for (const l of tail) console.log(`  ${l}`);
    if (r.code !== 0) failed++;
    if (!verdict(r.rows)) failed++;
  }
  return failed ? 1 : 0;
};

process.exit(await main());
