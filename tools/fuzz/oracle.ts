// Mutation fuzzing of the whole compiler as a process, with an invalid C oracle.
// From the repository root:
//
//   bun tools/fuzz/oracle.ts                         60 s with build/moxy
//   bun tools/fuzz/oracle.ts --time 1800 --jobs 6 --moxy build/asan/moxy
//   bun tools/fuzz/oracle.ts --replay dir            check the .mxy files in dir instead
//   bun tools/fuzz/oracle.ts --strict                invalid C fails the run too
//
// Each case is a seed from tests/, examples/ and std/ changed by a few structural
// mutations: whole declarations and balanced blocks spliced between files, token
// ranges dropped, duplicated or swapped, and names, literals and operators swapped
// for others the seeds use. libFuzzer (main.mxy) mutates bytes and finds lexer and
// parser crashes; these mutations keep most of a program intact, so cases reach
// the checker and code generator.
//
// A case is a finding when `moxy emit` crashes (any exit but 0 or 1, or a sanitizer
// report), runs past --timeout, or accepts the program and prints C that the C
// compiler rejects. Findings are written to --out, one per signature. Crashes and
// hangs fail the run; invalid C is listed, and fails it only with --strict.

import { mkdirSync, readdirSync, readFileSync, realpathSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, relative } from "node:path";

const root = join(dirname(import.meta.path), "..", "..");
process.chdir(root);

const args = process.argv.slice(2);
const value = (name: string, fallback: string) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};

const seconds = Number(value("--time", "60"));
const jobs = Number(value("--jobs", "4"));
const moxy = value("--moxy", "build/moxy");
const cc = value("--cc", process.env.CC ?? "cc");
const limit = Number(value("--timeout", "10"));
const out = value("--out", "build/fuzz/findings");
const replay = value("--replay", "");
const strict = args.includes("--strict");
let seed = Number(value("--seed", String(Date.now() % 2147483647)));

// a small deterministic generator, so `--seed n` repeats a run
const rand = (n: number) => {
  seed = (seed * 48271) % 2147483647;
  return seed % n;
};
const pick = <T>(xs: T[]): T => xs[rand(xs.length)];

type Tok = { text: string; kind: "id" | "num" | "str" | "op" | "space" };

const lexer = /\s+|\/\/[^\n]*|\/\*[\s\S]*?\*\/|#[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|[A-Za-z_]\w*|\d[\w.]*|\.\.\.|\.\.=|<<=|>>=|->|=>|::|\.\.|\?\?|\?\.|\|>|[-+*\/%&|^<>=!]=|&&|\|\||<<|>>|\+\+|--|[\s\S]/g;

const lex = (src: string): Tok[] =>
  (src.match(lexer) ?? []).map((text) => {
    if (/^\s|^\/[\/*]|^#/.test(text)) return { text, kind: "space" };
    if (/^[A-Za-z_]/.test(text)) return { text, kind: "id" };
    if (/^\d/.test(text)) return { text, kind: "num" };
    if (/^["']/.test(text)) return { text, kind: "str" };
    return { text, kind: "op" };
  });

const walk = (dir: string): string[] =>
  readdirSync(dir).flatMap((name) => {
    const p = join(dir, name);
    if (statSync(p).isDirectory()) return walk(p);
    return p.endsWith(".mxy") && statSync(p).size < 64 * 1024 ? [p] : [];
  });

type Seed = { path: string; toks: Tok[] };
const seeds: Seed[] = ["tests", "examples", "std"].flatMap(walk).map((path) => ({ path, toks: lex(readFileSync(path, "utf8")) }));

const pools = { id: [] as string[], num: [] as string[], str: [] as string[], op: [] as string[] };
for (const s of seeds) for (const t of s.toks) if (t.kind !== "space" && rand(8) === 0) pools[t.kind].push(t.text);

const open: Record<string, string> = { "(": ")", "[": "]", "{": "}" };

// [start, end) of the balanced group opening at i, or null
const group = (toks: Tok[], i: number): [number, number] | null => {
  const close = open[toks[i]?.text];
  if (!close) return null;
  let depth = 0;
  for (let j = i; j < toks.length; j++) {
    if (toks[j].text === toks[i].text) depth++;
    else if (toks[j].text === close && --depth === 0) return [i, j + 1];
  }
  return null;
};

const groups = (toks: Tok[], which: string) => {
  const found: [number, number][] = [];
  toks.forEach((t, i) => {
    if (t.text !== which) return;
    const g = group(toks, i);
    if (g) found.push(g);
  });
  return found;
};

// top-level declarations: runs of tokens ending in a depth-0 ';' or '}'
const decls = (toks: Tok[]) => {
  const found: [number, number][] = [];
  let depth = 0;
  let start = 0;
  toks.forEach((t, i) => {
    if (t.text === "{" || t.text === "(" || t.text === "[") depth++;
    if (t.text === "}" || t.text === ")" || t.text === "]") depth--;
    if (depth === 0 && (t.text === ";" || t.text === "}")) {
      found.push([start, i + 1]);
      start = i + 1;
    }
  });
  return found;
};

const solid = (toks: Tok[]) => toks.map((t, i) => [t, i] as const).filter(([t]) => t.kind !== "space").map(([, i]) => i);

const mutations: ((toks: Tok[]) => Tok[])[] = [
  // a block body from another file
  (toks) => {
    const here = groups(toks, pick(["{", "(", "["]));
    const donor = pick(seeds).toks;
    const there = groups(donor, toks[here[0]?.[0]]?.text ?? "{");
    if (!here.length || !there.length) return toks;
    const [a, b] = pick(here);
    const [c, d] = pick(there);
    return [...toks.slice(0, a), ...donor.slice(c, d), ...toks.slice(b)];
  },
  // a declaration from another file, before one of ours
  (toks) => {
    const donor = decls(pick(seeds).toks);
    const ours = decls(toks);
    if (!donor.length || !ours.length) return toks;
    const [c, d] = pick(donor);
    const at = pick(ours)[0];
    const from = pick(seeds).toks;
    return [...toks.slice(0, at), ...from.slice(c, Math.min(d, from.length)), ...toks.slice(at)];
  },
  // drop a token range
  (toks) => {
    const s = solid(toks);
    if (s.length < 2) return toks;
    const a = pick(s);
    const b = Math.min(toks.length, a + 1 + rand(6));
    return [...toks.slice(0, a), ...toks.slice(b)];
  },
  // duplicate a token range
  (toks) => {
    const s = solid(toks);
    if (!s.length) return toks;
    const a = pick(s);
    const b = Math.min(toks.length, a + 1 + rand(12));
    return [...toks.slice(0, b), ...toks.slice(a, b), ...toks.slice(b)];
  },
  // empty a balanced group
  (toks) => {
    const g = groups(toks, pick(["{", "(", "["]));
    if (!g.length) return toks;
    const [a, b] = pick(g);
    return [...toks.slice(0, a + 1), ...toks.slice(b - 1)];
  },
  // swap a name, literal or operator for another of its kind
  (toks) => {
    const s = solid(toks);
    if (!s.length) return toks;
    const copy = toks.slice();
    for (let n = 1 + rand(3); n > 0; n--) {
      const i = pick(s);
      const pool = pools[copy[i].kind as keyof typeof pools];
      if (pool?.length) copy[i] = { ...copy[i], text: pick(pool) };
    }
    return copy;
  },
  // a token from anywhere, anywhere
  (toks) => {
    const s = solid(toks);
    const donor = pick(seeds).toks;
    const ds = solid(donor);
    if (!s.length || !ds.length) return toks;
    const at = pick(s);
    return [...toks.slice(0, at), { text: " " + donor[pick(ds)].text + " ", kind: "op" }, ...toks.slice(at)];
  },
  // nest a group many times
  (toks) => {
    const g = groups(toks, pick(["(", "{", "["]));
    if (!g.length) return toks;
    const [a, b] = pick(g);
    const n = 1 + rand(200);
    const inner = toks.slice(a + 1, b - 1);
    const o = toks[a];
    const c = toks[b - 1];
    return [...toks.slice(0, a), ...Array(n).fill(o), ...inner, ...Array(n).fill(c), ...toks.slice(b)];
  },
];

const mutate = (s: Seed) => {
  let toks = s.toks;
  for (let n = 1 + rand(4); n > 0; n--) toks = pick(mutations)(toks);
  return toks.map((t) => t.text).join("");
};

// the real path: the compiler names the file by it in #line, and on macOS tmpdir()
// is /var/folders, a link to /private/var/folders, so no error would read as a line one
const work = join(realpathSync(tmpdir()), `moxyfuzz${process.pid}`);
mkdirSync(work, { recursive: true });
mkdirSync(out, { recursive: true });

const run = async (argv: string[], stdin?: string) => {
  // ulimit -v bounds memory where the kernel supports it (not macOS); the timeout bounds the rest
  const cmd = `ulimit -v 4000000 2>/dev/null; ulimit -f 2000000; exec "$@"`;
  const p = Bun.spawn(["sh", "-c", cmd, "sh", ...argv], {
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

const seen = new Set<string>();
const counts = { cases: 0, accepted: 0, rejected: 0, crash: 0, hang: 0, invalidc: 0 };

const record = (kind: string, sig: string, src: string, detail: string, dir: string) => {
  counts[kind as keyof typeof counts]++;
  const key = `${kind}:${sig}`;
  if (seen.has(key)) return;
  seen.add(key);
  const name = `${kind}${seen.size}`;
  writeFileSync(join(out, `${name}.mxy`), src);
  writeFileSync(join(out, `${name}.txt`), `${sig}\n-I${dir}\n\n${detail.slice(0, 20000)}`);
  console.log(`${kind}: ${sig} -> ${join(out, name)}.mxy`);
};

// strips positions and names so one bug gives one signature
const signature = (text: string) =>
  (text.split("\n").find((l) => /error|panic|Sanitizer|runtime error|internal/.test(l)) ?? text.split("\n")[0] ?? "")
    .replace(/[^\s:]*:\d+(:\d+)?/g, "")
    .replace(/'[^']*'/g, "''")
    .replace(/0x[0-9a-f]+/g, "")
    .replace(/\d+/g, "N")
    .trim()
    .slice(0, 160);

const check = async (src: string, dir: string, id: number) => {
  const file = join(work, `case${id}.mxy`);
  writeFileSync(file, src);
  const r = await run([moxy, "emit", `-I${dir}`, file]);
  counts.cases++;
  if (r.hung) return record("hang", "timeout", src, r.stderr, dir);
  const sanitizer = /^==\d+==ERROR: |^SUMMARY: \w+Sanitizer|^\S+:\d+:\d+: runtime error: /m.test(r.stderr);
  if ((r.code !== 0 && r.code !== 1) || sanitizer) return record("crash", signature(r.stderr) || `exit ${r.code}`, src, r.stderr, dir);
  if (r.code === 1) return void counts.rejected++;
  counts.accepted++;
  const c = await run([cc, "-std=c11", "-fsyntax-only", "-w", `-I${dir}`, "-x", "c", "-"], r.stdout);
  if (c.hung) return record("hang", "cc timeout", src, "", dir);
  if (c.code === 0) return;
  // an error at a line of the program may be C the program wrote (which the C compiler
  // is there to check); one anywhere else is in C the compiler made up
  const first = c.stderr.split("\n").find((l) => / error: /.test(l)) ?? "";
  const where = first.startsWith(file) ? "line" : "generated";
  record("invalidc", `${where} ${signature(c.stderr)}`, src, c.stderr, dir);
};

const report = () => console.log(Object.entries(counts).map(([k, v]) => `${k} ${v}`).join(", "));

const main = async () => {
  if (replay) {
    const files = walk(replay);
    for (let i = 0; i < files.length; i++) await check(readFileSync(files[i], "utf8"), dirname(files[i]), i);
  } else {
    const end = Date.now() + seconds * 1000;
    let id = 0;
    const worker = async () => {
      while (Date.now() < end) {
        const s = pick(seeds);
        await check(mutate(s), dirname(s.path), id++);
      }
    };
    await Promise.all(Array.from({ length: jobs }, worker));
  }
  rmSync(work, { recursive: true, force: true });
  report();
  // invalid C fails the run only with --strict: unknown names are C, so a mutated
  // program can be C the C compiler is right to reject, and each needs a person to judge
  const bad = counts.crash + counts.hang + (strict ? counts.invalidc : 0);
  if (bad) console.log(`findings in ${relative(root, out) || out}`);
  return bad ? 1 : 0;
};

process.exit(await main());
