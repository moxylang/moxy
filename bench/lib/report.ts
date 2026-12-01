// Result rows, the markdown table, and the regression check.

export type Extra = { ms: number; rss: number };

export type Row = {
  name: string;
  moxyMs: number;
  cMs: number;
  ratio: number;
  moxyRss: number;
  cRss: number;
  // rust and zig, when they were asked for with --langs
  extra?: Partial<Record<"rust" | "zig", Extra>>;
};

// informational: names whose ratio is reported but never fails the check
export type Baseline = { threshold: number; ratios: Record<string, number>; informational?: string[] };

const mb = (b: number) => (b / (1024 * 1024)).toFixed(1);

export const table = (rows: Row[]): string => {
  if (rows.some((r) => r.extra)) return wide(rows);
  const head = "| name | moxy ms | c ms | ratio | moxy RSS | c RSS |\n|---|---:|---:|---:|---:|---:|";
  const body = rows.map(
    (r) =>
      `| ${r.name} | ${r.moxyMs.toFixed(1)} | ${r.cMs.toFixed(1)} | ${r.ratio.toFixed(2)}x | ${mb(r.moxyRss)} MB | ${mb(r.cRss)} MB |`,
  );
  return [head, ...body].join("\n");
};

export const toBaseline = (rows: Row[], threshold: number): Baseline => ({
  threshold,
  ratios: Object.fromEntries(rows.map((r) => [r.name, Number(r.ratio.toFixed(3))])),
});

const over = (r: Row, base: Baseline): boolean => {
  const was = base.ratios[r.name];
  return was !== undefined && r.ratio > was * (1 + base.threshold);
};

const informational = (r: Row, base: Baseline): boolean => (base.informational ?? []).includes(r.name);

// Names whose ratio grew past the baseline by more than the threshold.
export const regressions = (rows: Row[], base: Baseline): Row[] =>
  rows.filter((r) => over(r, base) && !informational(r, base));

// The same for the informational names, which are printed but don't fail.
export const drifts = (rows: Row[], base: Baseline): Row[] =>
  rows.filter((r) => over(r, base) && informational(r, base));

export const describe = (r: Row, base: Baseline): string => {
  const was = base.ratios[r.name];
  const pct = ((r.ratio / was - 1) * 100).toFixed(1);
  return `${r.name}: ratio ${r.ratio.toFixed(3)} vs baseline ${was.toFixed(3)} (+${pct}%, limit +${base.threshold * 100}%)`;
};

const langNames = ["rust", "zig"] as const;

// The console table when rust or zig ran too: milliseconds and ratio to C.
const wide = (rows: Row[]): string => {
  const have = langNames.filter((l) => rows.some((r) => r.extra?.[l]));
  const head = ["name", "moxy", "c", ...have, "moxy/c"].join(" | ");
  const sep = ["---", ...Array(have.length + 3).fill("---:")].join("|");
  const body = rows.map((r) =>
    [
      r.name,
      r.moxyMs.toFixed(1),
      r.cMs.toFixed(1),
      ...have.map((l) => (r.extra?.[l] ? r.extra[l]!.ms.toFixed(1) : "-")),
      r.ratio.toFixed(2) + "x",
    ].join(" | "),
  );
  return [`| ${head} |`, `|${sep}|`, ...body.map((b) => `| ${b} |`)].join("\n");
};
