// cJSON against the Moxy port: parse and print a generated document.
//   CJSON=/path/to/cJSON bun examples/cjson/bench/run.ts [--records n] [--rounds n] [--runs n]
// Run from the repository root after `make`. Four programs, each parsing
// and compact-printing the same document `rounds` times per run:
//   cjson     bench/c.c with the original cJSON.c, cc -O2
//   port      bench/port.mxy, the Moxy API, moxy build --release
//   port C    bench/c.c with the port's C API (capi/), cc -O2
//   step 1    bench/c.c with cJSON.c renamed to .mxy and compiled by moxy, cc -O2
// Prints a Markdown table: median wall time and peak RSS over `runs` runs
// (after one warm-up), and the median of each phase as the programs time it.

import { existsSync, mkdirSync, statSync, unlinkSync } from "node:fs";
import { join } from "node:path";
import { machine } from "../../../bench/lib/machine.ts";
import { median } from "../../../bench/lib/measure.ts";

const arg = (name: string, d: number) => {
  const i = process.argv.indexOf(`--${name}`);
  return i > 0 ? Number(process.argv[i + 1]) : d;
};
const records = arg("records", 20000);
const rounds = arg("rounds", 10);
const runs = arg("runs", 5);
const cjson = process.env.CJSON;
if (!cjson) throw new Error("set CJSON to a cJSON 1.7.19 checkout");
const moxy = process.env.MOXY ?? "./build/moxy";
const here = import.meta.dir;
const out = "build/bench/cjson";
mkdirSync(out, { recursive: true });
const mac = process.platform === "darwin";

const run = async (cmd: string[]) => {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe" });
  const [stdout, stderr, code] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text(), p.exited]);
  if (code !== 0) throw new Error(`${cmd.join(" ")} exited ${code}\n${stderr}`);
  return { stdout, stderr };
};

const data = join(out, `data${records}.json`);
if (!existsSync(data)) await run([moxy, "run", join(here, "gen.mxy"), String(records), data]);
const mb = (statSync(data).size / 1e6).toFixed(1);

await run(["cc", "-O2", `-I${cjson}`, join(here, "c.c"), join(cjson, "cJSON.c"), "-lm", "-o", join(out, "cjson")]);
await run([moxy, "build", "--release", join(here, "port.mxy"), "-o", join(out, "port")]);
await run([moxy, "emit", join(here, "../capi/index.mxy"), "-o", join(out, "capi.c")]);
await run(["cc", "-O2", "-DNDEBUG", "-c", join(out, "capi.c"), "-o", join(out, "capi.o")]);
await run(["cc", "-O2", `-I${cjson}`, join(here, "c.c"), join(out, "capi.o"), "-lm", "-o", join(out, "portc")]);
await Bun.write(join(out, "cjson.mxy"), Bun.file(join(cjson, "cJSON.c")));
await run([moxy, "emit", join(out, "cjson.mxy"), "-o", join(out, "step1.c")]);
await run(["cc", "-O2", `-I${cjson}`, join(here, "c.c"), join(out, "step1.c"), "-lm", "-o", join(out, "step1")]);

// the three must print the same bytes
const prints: string[] = [];
for (const p of ["cjson", "port", "portc", "step1"]) {
  const file = join(out, `${p}.out.json`);
  await run([join(out, p), data, "1", file]);
  prints.push(await Bun.file(file).text());
  unlinkSync(file);
}
const same = prints.every((p) => p === prints[0]);

const phases = (err: string) => {
  const m = err.match(/parse ([\d.]+) ms\s+print ([\d.]+) ms\s+free ([\d.]+) ms/);
  return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : [0, 0, 0];
};
const rss = (err: string) => {
  const m = mac ? err.match(/(\d+)\s+maximum resident set size/) : err.match(/Maximum resident set size \(kbytes\):\s*(\d+)/);
  return m ? Number(m[1]) * (mac ? 1 : 1024) : 0;
};

const measure = async (bin: string) => {
  const cmd = ["/usr/bin/time", mac ? "-l" : "-v", join(out, bin), data, String(rounds)];
  await run(cmd);
  const wall: number[] = [], mem: number[] = [], ph: number[][] = [[], [], []];
  for (let i = 0; i < runs; i++) {
    const t0 = performance.now();
    const { stderr } = await run(cmd);
    wall.push(performance.now() - t0);
    mem.push(rss(stderr));
    phases(stderr).forEach((v, k) => ph[k].push(v));
  }
  return { wall: median(wall), mem: median(mem), ph: ph.map(median) };
};

const rows = [
  ["cJSON 1.7.19, cc -O2", await measure("cjson")],
  ["Moxy port, Moxy API (--release)", await measure("port")],
  ["Moxy port, cJSON C API", await measure("portc")],
  ["cJSON.c compiled by moxy (step 1)", await measure("step1")],
] as const;
const base = rows[0][1];
const m = await machine();
console.log(`${m.cpu}, ${m.os}, ${m.load}. ${m.tools.cc}.`);
console.log(`${records} records (${mb} MB, formatted), parsed and printed compact ${rounds} times per run; median of ${runs} runs.`);
console.log(`Same output from all four: ${same ? "yes" : "NO"}.\n`);
console.log("| | total | vs cJSON | parse | print | free | peak memory |");
console.log("|---|---:|---:|---:|---:|---:|---:|");
for (const [name, r] of rows) {
  const [p, q, f] = r.ph.map((x) => `${Math.round(x)} ms`);
  console.log(`| ${name} | ${Math.round(r.wall)} ms | ${(r.wall / base.wall).toFixed(2)}x | ${p} | ${q} | ${f} | ${(r.mem / 2 ** 20).toFixed(1)} MB |`);
}
