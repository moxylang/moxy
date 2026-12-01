// Is a series flat? The growth its least-squares line shows across the
// window, and the change between its first and last quarters' means, both
// within a tolerance, widened to the series' own noise (the spread of the
// samples around the line) so a busy series isn't failed for wobbling.

export type Trend = {
  start: number;
  end: number;
  min: number;
  max: number;
  perHour: number; // the fitted slope, in units per hour
  growth: number; // the fitted line's rise across the window
  drift: number; // last quarter's mean minus the first quarter's
  noise: number; // standard deviation around the line
  flat: boolean;
};

const mean = (xs: number[]) => xs.reduce((a, b) => a + b, 0) / Math.max(xs.length, 1);

export const slope = (ts: number[], ys: number[]): number => {
  const mt = mean(ts);
  const my = mean(ys);
  let num = 0;
  let den = 0;
  for (let i = 0; i < ts.length; i++) {
    num += (ts[i] - mt) * (ys[i] - my);
    den += (ts[i] - mt) ** 2;
  }
  return den ? num / den : 0;
};

// ts in seconds; tolerance in the series' units
export const trend = (ts: number[], ys: number[], tolerance: number): Trend => {
  const k = slope(ts, ys);
  const mt = mean(ts);
  const my = mean(ys);
  const noise = Math.sqrt(mean(ys.map((y, i) => (y - (my + k * (ts[i] - mt))) ** 2)));
  const growth = k * (ts[ts.length - 1] - ts[0]);
  const q = Math.max(1, Math.floor(ys.length / 4));
  const drift = mean(ys.slice(-q)) - mean(ys.slice(0, q));
  const allowed = Math.max(tolerance, 2 * noise);
  return {
    start: ys[0],
    end: ys[ys.length - 1],
    min: Math.min(...ys),
    max: Math.max(...ys),
    perHour: k * 3600,
    growth,
    drift,
    noise,
    flat: growth <= allowed && drift <= allowed,
  };
};
