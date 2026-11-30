// The self-compile budget. From the repository root:
//
//   bun bench/budget.ts               fail if `moxy emit src/main.mxy` takes more than 2x the C lexer pass
//   bun bench/budget.ts --runs 21 --limit 1.8
//
// The roadmap keeps compiling the compiler under 100 ms. Milliseconds depend on the
// machine, so CI checks a ratio instead, against the same C lexer-only pass over src/
// that the selfcompile benchmark uses. On an Apple silicon Mac the pass takes about 45 ms,
// so a 123 ms emit there is 2.7x and a 60 ms one 1.3x, and 2x sits near the 100 ms budget
// with room for noise. The benchmark's 5% check catches small slowdowns against its
// baseline; this one catches the compiler drifting past the budget even when the baseline
// has drifted along with it.

import { existsSync } from "node:fs";
import { dirname, join } from "node:path";
import { build, measure } from "./lib/measure";
import { suite } from "./lib/suite";

const root = join(dirname(import.meta.path), "..");
process.chdir(root);

const args = process.argv.slice(2);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};

const runs = Number(value("--runs", "15"));
const limit = Number(value("--limit", "2"));
const self = suite.find((b) => b.name === "selfcompile")!;

const ratio = async (n: number) => {
  const moxy = await measure(self.moxy.run, n);
  const c = await measure(self.c.run, n);
  const r = moxy.ms / c.ms;
  console.log(`moxy emit src/main.mxy ${moxy.ms.toFixed(1)} ms, C lexer pass ${c.ms.toFixed(1)} ms: ${r.toFixed(2)}x (limit ${limit}x)`);
  return r;
};

const main = async (): Promise<number> => {
  if (!existsSync("build/moxy")) {
    console.error("build/moxy not found: run `make` first");
    return 2;
  }
  if (self.c.build) await build(self.c.build, self.c.run[0]);
  // a shared machine can be slow for one batch; only a second, longer one fails
  if ((await ratio(runs)) <= limit) return 0;
  console.error(`over the limit; measuring again with ${runs * 3} runs`);
  if ((await ratio(runs * 3)) <= limit) return 0;
  console.error(`self-compile is over budget: more than ${limit}x the C lexer pass`);
  return 1;
};

process.exit(await main());
