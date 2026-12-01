// Moxy benchmark runner. From the repository root:
//
//   bun bench/run.ts                  build, run, print a markdown table, write bench/results.json
//   bun bench/run.ts --check          fail if a ratio to C regressed more than 5% against bench/baseline.json
//   bun bench/run.ts --update         write the measured ratios to bench/baseline.json
//   bun bench/run.ts --runs 11 --only nbody,wordcount
//   bun bench/run.ts --langs moxy,c,rust,zig --runs 21 --page
//                                     also run Rust and Zig; --page writes docs/benchmarks.md
//   bun bench/run.ts --render         rewrite docs/benchmarks.md from the last bench/results.json
//                                     (after editing bench/commentary.md)
//
// Needs ./build/moxy (run `make` first), cc, and /usr/bin/time; rustc and zig for --langs.

import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { build, measure } from "./lib/measure";
import { describe, drifts, regressions, table, toBaseline, type Baseline, type Row } from "./lib/report";
import { suite, type Bench, type Lang } from "./lib/suite";
import { machine } from "./lib/machine";
import { page } from "./lib/page";

const root = join(dirname(import.meta.path), "..");
process.chdir(root);

const args = process.argv.slice(2);
const flag = (name: string) => args.includes(name);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};

const runs = Number(value("--runs", "9"));
const only = value("--only", "").split(",").filter(Boolean);
// moxy and c always run: the ratio and the regression check need them.
const langs = [...new Set(["moxy", "c", ...value("--langs", "moxy,c").split(",").filter(Boolean)])] as Lang[];
const extras = (["rust", "zig"] as const).filter((l) => langs.includes(l));
const baselinePath = "bench/baseline.json";
const threshold = 0.05;

const run = async (b: Bench, n: number): Promise<Row> => {
  const moxy = await measure(b.moxy.run, n);
  const c = await measure(b.c.run, n);
  if (b.compare && moxy.stdout !== c.stdout) {
    throw new Error(`${b.name}: moxy and c print different results\nmoxy: ${moxy.stdout}\nc:    ${c.stdout}`);
  }
  const row: Row = { name: b.name, moxyMs: moxy.ms, cMs: c.ms, ratio: moxy.ms / c.ms, moxyRss: moxy.rss, cRss: c.rss };
  for (const l of extras) {
    const side = b[l];
    if (!side) continue; // selfcompile has no Rust or Zig version
    const t = await measure(side.run, n);
    if (b.compare && t.stdout !== c.stdout) {
      throw new Error(`${b.name}: ${l} and c print different results\n${l}: ${t.stdout}\nc:    ${c.stdout}`);
    }
    (row.extra ??= {})[l] = { ms: t.ms, rss: t.rss };
  }
  return row;
};

const main = async (): Promise<number> => {
  if (flag("--render")) {
    const last = JSON.parse(readFileSync("bench/results.json", "utf8"));
    if (!last.machine) throw new Error("bench/results.json has no machine: run with --page first");
    writeFileSync("docs/benchmarks.md", page(last.rows, last.runs, last.machine));
    console.error("wrote docs/benchmarks.md");
    return 0;
  }
  if (!existsSync("build/moxy")) {
    console.error("build/moxy not found: run `make` first");
    return 2;
  }
  const picked = only.length ? suite.filter((b) => only.includes(b.name)) : suite;

  for (const b of picked) {
    for (const side of [b.moxy, b.c, ...extras.map((l) => b[l])]) {
      if (!side) continue;
      if (side.build) await build(side.build, side.run[0]);
    }
  }

  const rows: Row[] = [];
  for (const b of picked) {
    process.stderr.write(`running ${b.name}\n`);
    rows.push(await run(b, runs));
  }

  const baseline: Baseline | null = existsSync(baselinePath)
    ? JSON.parse(readFileSync(baselinePath, "utf8"))
    : null;

  // A noisy machine can push one benchmark over the line. Measure the offenders
  // again with more runs before calling it a regression.
  if (flag("--check") && baseline) {
    for (const bad of regressions(rows, baseline)) {
      process.stderr.write(`re-running ${bad.name} with ${runs * 3} runs\n`);
      const b = suite.find((s) => s.name === bad.name)!;
      rows[rows.indexOf(bad)] = await run(b, runs * 3);
    }
  }

  console.log(table(rows));
  const where = await machine();
  writeFileSync(
    "bench/results.json",
    JSON.stringify({ platform: process.platform, arch: process.arch, runs, machine: where, rows }, null, 2) + "\n",
  );

  if (flag("--page")) {
    if (extras.length < 2) throw new Error("--page needs --langs moxy,c,rust,zig");
    writeFileSync("docs/benchmarks.md", page(rows, runs, where));
    console.error("wrote docs/benchmarks.md");
  }

  if (flag("--update")) {
    const merged = baseline ?? { threshold, ratios: {} };
    Object.assign(merged.ratios, toBaseline(rows, threshold).ratios);
    merged.threshold = threshold;
    writeFileSync(baselinePath, JSON.stringify(merged, null, 2) + "\n");
    console.error(`wrote ${baselinePath}`);
  }

  if (flag("--check")) {
    if (!baseline) {
      console.error(`${baselinePath} missing: run with --update first`);
      return 2;
    }
    for (const r of drifts(rows, baseline)) console.error("informational, not failing: " + describe(r, baseline));
    const bad = regressions(rows, baseline);
    if (bad.length) {
      console.error("\nregressions:");
      for (const r of bad) console.error("  " + describe(r, baseline));
      return 1;
    }
    console.error("\nno regression above " + threshold * 100 + "%");
  }
  return 0;
};

process.exit(await main());
