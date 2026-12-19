// Pure helpers for the replay page: overview data, the chart window, time text.

/** |a| (m/s²) of each 6-value sample row. */
export function magnitudes(samples) {
  const n = Math.floor(samples.length / 6);
  const out = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const x = samples[i * 6], y = samples[i * 6 + 1], z = samples[i * 6 + 2];
    out[i] = Math.sqrt(x * x + y * y + z * z);
  }
  return out;
}

/** The smallest and largest value in each of `buckets` equal slices of values, so a
 *  recording of any length draws as one column per pixel without hiding a spike. */
export function bucketMinMax(values, buckets) {
  const min = new Float32Array(buckets);
  const max = new Float32Array(buckets);
  const n = values.length;
  for (let b = 0; b < buckets; b++) {
    const from = Math.floor((b * n) / buckets);
    const to = Math.max(from + 1, Math.floor(((b + 1) * n) / buckets));
    let lo = Infinity, hi = -Infinity;
    for (let i = from; i < to && i < n; i++) {
      if (values[i] < lo) lo = values[i];
      if (values[i] > hi) hi = values[i];
    }
    min[b] = lo === Infinity ? 0 : lo;
    max[b] = hi === -Infinity ? 0 : hi;
  }
  return { min, max };
}

/** Sample indices [start, end) shown when the playhead is at t seconds: the window ends at
 *  the sample under the playhead. */
export function windowRange(t, windowS, rate, n) {
  const end = Math.min(n, Math.max(1, Math.floor(t * rate) + 1));
  const start = Math.max(0, end - Math.ceil(windowS * rate));
  return { start, end };
}

/** "m:ss.s", or "h:mm:ss.s" from an hour. */
export function formatTime(s) {
  const tenths = Math.round(Math.max(0, s) * 10);
  const sec = ((tenths % 600) / 10).toFixed(1).padStart(4, '0');
  const min = Math.floor(tenths / 600);
  if (min < 60) return `${min}:${sec}`;
  return `${Math.floor(min / 60)}:${String(min % 60).padStart(2, '0')}:${sec}`;
}
