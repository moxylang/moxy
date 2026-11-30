// Result rows, the markdown table, and the regression check.

export type Row = {
  name: string;
  moxyMs: number;
  cMs: number;
  ratio: number;
  moxyRss: number;
  cRss: number;
};

export type Baseline = { threshold: number; ratios: Record<string, number> };

const mb = (b: number) => (b / (1024 * 1024)).toFixed(1);

export const table = (rows: Row[]): string => {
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

// Names whose ratio grew past the baseline by more than the threshold.
export const regressions = (rows: Row[], base: Baseline): Row[] =>
  rows.filter((r) => {
    const was = base.ratios[r.name];
    return was !== undefined && r.ratio > was * (1 + base.threshold);
  });

export const describe = (r: Row, base: Baseline): string => {
  const was = base.ratios[r.name];
  const pct = ((r.ratio / was - 1) * 100).toFixed(1);
  return `${r.name}: ratio ${r.ratio.toFixed(3)} vs baseline ${was.toFixed(3)} (+${pct}%, limit +${base.threshold * 100}%)`;
};
