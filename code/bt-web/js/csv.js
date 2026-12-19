// Recording CSV: a `# key value` comment header, then t_s,ax,ay,az,gx,gy,gz in SI units.

const COLUMNS = 't_s,ax,ay,az,gx,gy,gz';
const KEYS = { board: 'board', rate_hz: 'rateHz', samples: 'samples', duration_s: 'durationS', firmware: 'firmware' };

/** meta {board, rateHz, samples, durationS, firmware}; samples a Float32Array of 6-value rows.
 *  t_s of sample i is i × durationS ÷ samples (the measured rate, not the nominal one). */
export function toCsv(meta, samples) {
  const n = Math.floor(samples.length / 6);
  const dt = n > 0 ? meta.durationS / n : 0;
  const out = [
    `# board ${meta.board}`,
    `# rate_hz ${meta.rateHz}`,
    `# samples ${n}`,
    `# duration_s ${meta.durationS}`,
    `# firmware ${meta.firmware}`,
    COLUMNS,
  ];
  for (let i = 0; i < n; i++) {
    const r = [(i * dt).toFixed(4)];
    for (let k = 0; k < 6; k++) r.push(samples[i * 6 + k].toFixed(k < 3 ? 2 : 3));
    out.push(r.join(','));
  }
  return out.join('\n') + '\n';
}

/** {meta, samples} from toCsv's output; throws Error('not a lapbuddy recording') otherwise. */
export function parseCsv(text) {
  const bad = () => new Error('not a lapbuddy recording');
  const lines = text.split(/\r?\n/);
  const meta = {};
  let i = 0;
  for (; i < lines.length && lines[i].startsWith('#'); i++) {
    const m = /^# (\w+) (.*)$/.exec(lines[i]);
    if (m && KEYS[m[1]]) meta[KEYS[m[1]]] = m[2];
  }
  if (lines[i] !== COLUMNS || meta.board === undefined || meta.rateHz === undefined) throw bad();
  meta.rateHz = Number(meta.rateHz);
  meta.samples = Number(meta.samples);
  meta.durationS = Number(meta.durationS);
  const rows = lines.slice(i + 1).filter((l) => l.trim() !== '');
  const samples = new Float32Array(rows.length * 6);
  rows.forEach((l, r) => {
    const f = l.split(',').map(Number);
    if (f.length !== 7 || f.some(Number.isNaN)) throw bad();
    samples.set(f.slice(1), r * 6);
  });
  return { meta: { ...meta, samples: rows.length }, samples };
}
