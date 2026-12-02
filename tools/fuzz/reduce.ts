// Shrinks a fuzz finding to a small program with the same failure. From the
// repository root:
//
//   bun tools/fuzz/reduce.ts finding.mxy [--moxy build/moxy] [--match text] > small.mxy
//
// The failure is kept when `moxy emit` fails the same way: the same kind (crash,
// hang or invalid C) and, for a crash or invalid C, an error line containing --match
// (by default the first error line of the original with its positions removed).
// Lines go first, then tokens.

import { readFileSync, writeFileSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const args = process.argv.slice(2);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};
const file = args[0];
const moxy = value("--moxy", "build/moxy");
const cc = value("--cc", process.env.CC ?? "cc");
const limit = Number(value("--timeout", "10"));
const include = value("-I", "");

const work = mkdtempSync(join(tmpdir(), "moxyreduce"));
const path = join(work, "case.mxy");

const run = async (argv: string[], stdin?: string) => {
  const p = Bun.spawn(["sh", "-c", `ulimit -v 4000000 2>/dev/null; exec "$@"`, "sh", ...argv], {
    stdin: stdin === undefined ? "ignore" : new TextEncoder().encode(stdin),
    stdout: "pipe",
    stderr: "pipe",
    env: { ...process.env, ASAN_OPTIONS: "detect_leaks=0", NO_COLOR: "1" },
  });
  let hung = false;
  const timer = setTimeout(() => {
    hung = true;
    p.kill(9);
  }, limit * 1000);
  const [stdout, stderr] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]);
  const code = await p.exited;
  clearTimeout(timer);
  return { code, stdout, stderr, hung };
};

type Outcome = { kind: string; text: string };

const outcome = async (src: string): Promise<Outcome> => {
  writeFileSync(path, src);
  const r = await run([moxy, "emit", ...(include ? [`-I${include}`] : []), path]);
  if (r.hung) return { kind: "hang", text: "" };
  if ((r.code !== 0 && r.code !== 1) || /^==\d+==ERROR: |^\S+:\d+:\d+: runtime error: /m.test(r.stderr))
    return { kind: "crash", text: r.stderr };
  if (r.code === 1) return { kind: "rejected", text: r.stderr };
  const c = await run([cc, "-std=c11", "-fsyntax-only", "-w", "-x", "c", "-"], r.stdout);
  if (c.code !== 0) return { kind: "invalidc", text: c.stderr };
  return { kind: "ok", text: "" };
};

const firstError = (text: string) =>
  (text.split("\n").find((l) => /error|panic|Sanitizer/.test(l)) ?? "")
    .replace(/^.*?(error|panic)/, "$1")
    .replace(/'[^']*'/g, "")
    .trim();

const original = readFileSync(file, "utf8");
const want = await outcome(original);
if (want.kind === "ok" || want.kind === "rejected") {
  console.error(`reduce: ${file} does not fail (${want.kind})`);
  process.exit(2);
}
const match = value("--match", firstError(want.text));
console.error(`reduce: keeping ${want.kind}${match ? `: ${match}` : ""}`);

const keeps = async (src: string) => {
  const o = await outcome(src);
  if (o.kind !== want.kind) return false;
  if (o.kind === "hang") return true;
  return o.text.includes(match) || firstError(o.text).includes(match);
};

// ddmin over chunks of a list
const shrink = async (items: string[], join: string) => {
  let n = 2;
  while (items.length >= 2) {
    const size = Math.ceil(items.length / n);
    let cut = false;
    for (let i = 0; i < items.length; i += size) {
      const rest = [...items.slice(0, i), ...items.slice(i + size)];
      if (await keeps(rest.join(join))) {
        items = rest;
        n = Math.max(n - 1, 2);
        cut = true;
        break;
      }
    }
    if (!cut) {
      if (n >= items.length) break;
      n = Math.min(n * 2, items.length);
    }
  }
  return items;
};

let src = (await shrink(original.split("\n"), "\n")).join("\n");
const toks = src.match(/\s+|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|\w+|[\s\S]/g) ?? [];
src = (await shrink(toks.filter((t) => !/^\s+$/.test(t) || t.includes("\n")), " ")).join(" ");
// drop the spaces the token pass added where the program still fails without them
const tidy = src.replace(/ *\n */g, "\n").replace(/\n{2,}/g, "\n");
console.log((await keeps(tidy)) ? tidy : src);
rmSync(work, { recursive: true, force: true });
