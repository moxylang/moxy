// Resource budgets: what building and running Moxy programs costs, against
// the limits in bench/budget.json. From the repository root (or `make budget`):
//
//   bun bench/budget.ts               measure everything, fail on any limit exceeded
//   bun bench/budget.ts --update      record this machine's values, with headroom, as its platform's limits
//   bun bench/budget.ts --runs 21 --limit 1.8   (the emit ratio's limit; default: the platform's, else 2)
//
// Measured: the compiler's peak memory and time emitting itself, the stripped
// release binaries of a hello world and of an std/http server, the C that
// hello world emits (nearly all of it the runtime), memory and threads of
// both programs while idle, and the per-user cache on disk (run after
// `make test` for a meaningful number; every cache in it has a cap).
//
// Limits are kept per platform (darwin, linux). Times depend on the machine,
// so only the self-compile ratio is checked: `moxy emit src/main.mxy` against
// the C lexer-only pass over src/ that the selfcompile benchmark uses. The
// roadmap keeps compiling the compiler under 100 ms; on an Apple silicon Mac
// the C pass takes about 45 ms, so 2x sits near that budget with room for
// noise. The ratio still depends on the machine: on CI's x86_64 Ubuntu the C
// pass is relatively faster and the same compiler measures 3.2x to 3.7x, so
// each platform keeps its own ratio limit. Wall and CPU milliseconds are recorded but not checked. Thread
// counts beyond the CPU count are checked, since the pool starts one worker
// per CPU.

import { copyFileSync, existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from "node:fs";
import { cpus } from "node:os";
import { dirname, join } from "node:path";
import { du, cacheRoot } from "./lib/disk";
import { idle } from "./lib/idle";
import { build, measure } from "./lib/measure";
import { suite } from "./lib/suite";

const root = join(dirname(import.meta.path), "..");
process.chdir(root);

const args = process.argv.slice(2);
const flag = (name: string) => args.includes(name);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};

const runs = Number(value("--runs", "15"));
const ratioFlag = value("--limit", "");
const file = "bench/budget.json";
const platform = process.platform;
const out = "build/budget";

type Entry = { current: number; limit: number | null };
type Budgets = Record<string, Record<string, Entry>>;

type Metric = {
  id: string;
  what: string;
  unit: "bytes" | "ms" | "x" | "count";
  headroom: (v: number) => number | null; // the limit --update records; null: not checked
};

const times = (k: number) => (v: number) => Math.ceil(v * k);
const plus = (k: number) => (v: number) => v + k;
const none = () => null;

const metrics: Metric[] = [
  { id: "emitRatio", what: "self-compile emit / C lexer pass", unit: "x", headroom: () => ratioLimit() },
  { id: "emitWall", what: "self-compile emit, wall", unit: "ms", headroom: none },
  { id: "emitCpu", what: "self-compile emit, CPU", unit: "ms", headroom: none },
  { id: "compilerRss", what: "compiler peak memory, self-compile", unit: "bytes", headroom: times(1.25) },
  { id: "helloBinary", what: "hello world, stripped release binary", unit: "bytes", headroom: times(1.15) },
  { id: "serverBinary", what: "std/http server, stripped release binary", unit: "bytes", headroom: times(1.15) },
  { id: "runtimeC", what: "C emitted for hello world (the runtime)", unit: "bytes", headroom: times(1.1) },
  { id: "helloRss", what: "hello world idle, resident", unit: "bytes", headroom: times(1.5) },
  { id: "helloThreads", what: "hello world idle, threads", unit: "count", headroom: plus(0) },
  { id: "serverRss", what: "std/http server idle, resident", unit: "bytes", headroom: times(1.5) },
  { id: "serverThreads", what: "std/http server idle, threads beyond CPUs", unit: "count", headroom: () => 3 },
  { id: "cacheBytes", what: "per-user cache on disk", unit: "bytes", headroom: (v) => Math.max(times(1.5)(v), 48 << 20) },
];

const show = (v: number | null, unit: Metric["unit"]): string => {
  if (v === null) return "-";
  if (unit === "bytes") return v >= 1 << 20 ? `${(v / 2 ** 20).toFixed(1)} MB` : `${(v / 1024).toFixed(0)} KB`;
  if (unit === "ms") return `${v.toFixed(0)} ms`;
  if (unit === "x") return `${v.toFixed(2)}x`;
  return String(v);
};

const sh = async (cmd: string[]): Promise<string> => {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "inherit" });
  const text = await new Response(p.stdout).text();
  if ((await p.exited) !== 0) throw new Error(`failed: ${cmd.join(" ")}`);
  return text;
};

// a release build of bench/budget/<name>.mxy, and its stripped size
const release = async (name: string): Promise<{ bin: string; size: number }> => {
  const bin = `${out}/${name}`;
  await build(["./build/moxy", "build", "--release", `bench/budget/${name}.mxy`, "-o", bin], bin);
  copyFileSync(bin, `${bin}.stripped`);
  await sh(["strip", `${bin}.stripped`]);
  return { bin, size: statSync(`${bin}.stripped`).size };
};

// a shared machine can be slow for one batch; a second, longer one decides
const emit = async () => {
  const self = suite.find((b) => b.name === "selfcompile")!;
  if (self.c.build) await build(self.c.build, self.c.run[0]);
  let moxy = await measure(self.moxy.run, runs);
  let c = await measure(self.c.run, runs);
  if (moxy.ms / c.ms > ratioLimit()) {
    moxy = await measure(self.moxy.run, runs * 3);
    c = await measure(self.c.run, runs * 3);
  }
  return { ratio: moxy.ms / c.ms, wall: moxy.ms, cpu: moxy.cpu, rss: moxy.rss };
};

const measureAll = async (): Promise<Record<string, number>> => {
  mkdirSync(out, { recursive: true });
  const e = await emit();
  const hello = await release("hello");
  const server = await release("server");
  const runtimeC = (await sh(["./build/moxy", "emit", "bench/budget/hello.mxy"])).length;
  const h = await idle([hello.bin]);
  const s = await idle([server.bin]);
  const cache = du(cacheRoot());
  return {
    emitRatio: e.ratio,
    emitWall: e.wall,
    emitCpu: e.cpu,
    compilerRss: e.rss,
    helloBinary: hello.size,
    serverBinary: server.size,
    runtimeC,
    helloRss: h.rss,
    helloThreads: h.threads,
    serverRss: s.rss,
    serverThreads: s.threads - cpus().length,
    cacheBytes: cache,
  };
};

// --limit, else the platform's recorded limit, else 2
let recordedRatio: number | null = null;
const ratioLimit = (): number => (ratioFlag ? Number(ratioFlag) : (recordedRatio ?? 2));

const main = async (): Promise<number> => {
  if (!existsSync("build/moxy")) {
    console.error("build/moxy not found: run `make` first");
    return 2;
  }
  const budgets: Budgets = existsSync(file) ? JSON.parse(readFileSync(file, "utf8")) : {};
  const mine = budgets[platform] ?? {};
  recordedRatio = mine.emitRatio?.limit ?? null;
  const got = await measureAll();
  let over = 0;
  console.log(`| ${platform} (${cpus().length} CPUs) | now | limit | |`);
  console.log("|---|---:|---:|---|");
  for (const m of metrics) {
    const v = got[m.id];
    const limit = flag("--update") || m.id === "emitRatio" ? m.headroom(v) : (mine[m.id]?.limit ?? null);
    const bad = limit !== null && v > limit;
    if (bad) over++;
    console.log(`| ${m.what} | ${show(v, m.unit)} | ${show(limit, m.unit)} | ${bad ? "OVER" : ""} |`);
    if (flag("--update")) mine[m.id] = { current: m.unit === "x" ? Number(v.toFixed(2)) : Math.round(v), limit };
  }
  if (flag("--update")) {
    budgets[platform] = mine;
    writeFileSync(file, JSON.stringify(budgets, null, 2) + "\n");
    console.log(`\nrecorded ${platform} in ${file}`);
    return 0;
  }
  if (!budgets[platform]) console.log(`\nno budget recorded for ${platform}: only the emit ratio is checked`);
  if (over) console.error(`\n${over} over budget (limits in ${file})`);
  return over ? 1 : 0;
};

process.exit(await main());
