// Moxy benchmark runner. From the repository root:
//
//   bun bench/run.ts                  build, run, print a markdown table, write bench/results.json
//   bun bench/run.ts --check          fail if a ratio to C regressed more than 5% against bench/baseline.json
//   bun bench/run.ts --update         write the measured ratios to bench/baseline.json
//   bun bench/run.ts --runs 11 --only nbody,wordcount
//
// Needs ./build/moxy (run `make` first), cc, and /usr/bin/time.

import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { build, measure } from "./lib/measure";
import { describe, regressions, table, toBaseline, type Baseline, type Row } from "./lib/report";
import { suite, type Bench } from "./lib/suite";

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
const baselinePath = "bench/baseline.json";
const threshold = 0.05;

const run = async (b: Bench, n: number): Promise<Row> => {
  const moxy = await measure(b.moxy.run, n);
  const c = await measure(b.c.run, n);
  if (b.compare && moxy.stdout !== c.stdout) {
    throw new Error(`${b.name}: moxy and c print different results\nmoxy: ${moxy.stdout}\nc:    ${c.stdout}`);
  }
  return { name: b.name, moxyMs: moxy.ms, cMs: c.ms, ratio: moxy.ms / c.ms, moxyRss: moxy.rss, cRss: c.rss };
};

const main = async (): Promise<number> => {
  if (!existsSync("build/moxy")) {
    console.error("build/moxy not found: run `make` first");
    return 2;
  }
  const picked = only.length ? suite.filter((b) => only.includes(b.name)) : suite;

  for (const b of picked) {
    for (const side of [b.moxy, b.c]) {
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
  writeFileSync(
    "bench/results.json",
    JSON.stringify({ platform: process.platform, arch: process.arch, runs, rows }, null, 2) + "\n",
  );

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
