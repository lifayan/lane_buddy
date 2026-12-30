// The numbers at the top of a swim report, live or saved: distance per stroke, the time span and
// the tiles, as display texts. The app's rec/ReportSummary.kt gives the same; the shared cases are
// "reportSummary" in test/protocol-cases.json.
import { oneDecimal } from './report-temps.js';

const UNKNOWN = '—';
const STROKES = { freestyle: 'Freestyle', backstroke: 'Backstroke', '?': 'Unknown stroke' };

const two = (n) => String(n).padStart(2, '0');
const tenths = (seconds) => Math.round(seconds * 10); // the board's times have one decimal
const metresText = (m) => m.toLocaleString('en-US');
const degrees = (c) => (c === null ? UNKNOWN : oneDecimal(c));

/** H:MM:SS */
function duration(t) {
  const s = Math.round(t / 10);
  return `${Math.floor(s / 3600)}:${two(Math.floor(s / 60) % 60)}:${two(s % 60)}`;
}

/** HH:mm, local */
function clock(ms) {
  const at = new Date(ms);
  return `${two(at.getHours())}:${two(at.getMinutes())}`;
}

/* M:SS under an hour, H:MM:SS from an hour. */
function restText(t) {
  const s = Math.round(t / 10);
  return s >= 3600 ? duration(t) : `${Math.floor(s / 60)}:${two(s % 60)}`;
}

/** The rests between sets, [{afterLength, seconds, text}]: wherever the set number changes, from
 *  the end of the set's last length (start + time) to the start of the next set's first length. */
export function reportRests(lengths) {
  const rests = [];
  for (let i = 1; i < lengths.length; i++) {
    const a = lengths[i - 1];
    const b = lengths[i];
    if (a.set === b.set) continue;
    const gap = Math.max(0, tenths(b.start) - tenths(a.start) - tenths(a.secs));
    rests.push({ afterLength: a.n, seconds: gap / 10, text: restText(gap) });
  }
  return rests;
}

/** The sum of the rests, as the Total rest tile shows it. */
export const restTotal = (rests) => restText(rests.reduce((sum, r) => sum + tenths(r.seconds), 0));

/* {name, metres} per stroke, the largest distance first; by lengths without a pool length. */
function strokeList(lengths) {
  const got = new Map();
  for (const l of lengths) {
    const s = got.get(l.stroke) ?? { count: 0, tenths: null };
    s.count++;
    if (l.metres !== null) s.tenths = (s.tenths ?? 0) + Math.round(l.metres * 10);
    got.set(l.stroke, s);
  }
  return [...got]
    .sort(([, a], [, b]) => (b.tenths ?? 0) - (a.tenths ?? 0) || b.count - a.count)
    .map(([stroke, s]) => ({ name: STROKES[stroke], metres: s.tenths === null ? null : s.tenths / 10 }));
}

/** {strokes, span, rests, tiles} of a report as collectReport gives it. startMs: when the report
 *  started, null when unknown; temps: a saved report's {imu, chip}; water: its estimated water
 *  temperature (waterTemp in report-temps.js), null without one. The temp tile is Water temp
 *  with an estimate, else Board temp with the board's median. */
export function reportSummary({ pool, lengths, end }, { startMs = null, temps = null, water = null } = {}) {
  const first = lengths[0];
  const last = lengths.at(-1);
  const lastEnd = last && tenths(last.start) + tenths(last.secs);
  const swim = lengths.reduce((sum, l) => sum + tenths(l.secs), 0);
  const full = lengths.filter((l) => l.full);
  const rests = reportRests(lengths);
  const pace = end.metres ? Math.round(swim * 10 / end.metres) : null; // seconds per 100 m

  const tile = (key, label, value, unit = '') =>
    (value === null ? { key, label, value: UNKNOWN, unit: '' } : { key, label, value, unit });
  const tiles = [
    tile('swim', 'Swim time', duration(swim)),
    tile('elapsed', 'Elapsed time', first ? duration(lastEnd - tenths(first.start)) : null),
    tile('distance', 'Distance', end.metres === null ? null : metresText(end.metres), 'M'),
    tile('pace', 'Avg. pace', pace === null ? null : `${Math.floor(pace / 60)}'${two(pace % 60)}"`, '/100m'),
    tile('lengths', 'Lengths', String(lengths.length)),
    tile('pool', 'Pool length', pool === null ? null : metresText(pool), 'M'),
    tile('sets', 'Sets', String(new Set(lengths.map((l) => l.set)).size)),
    tile('rest', 'Total rest', restTotal(rests)),
    tile('strokes', 'Avg. strokes',
      full.length ? String(Math.round(full.reduce((sum, l) => sum + l.strokes, 0) / full.length)) : null,
      '/length'),
  ];
  const imu = temps?.imu;
  const chip = temps?.chip?.median ?? null;
  const board = imu && imu.median !== null ? `start ${degrees(imu.start)}, end ${degrees(imu.end)}` : '';
  const chipText = chip === null ? '' : `chip ${degrees(chip)}°`;
  if (water !== null) {
    const parts = [board && `board median ${degrees(imu.median)}°, ${board}`, chipText].filter(Boolean);
    const sub = ['estimated', parts.join(', ')].filter(Boolean).join(' · ');
    tiles.push({ ...tile('temp', 'Water temp', `${degrees(water)}°`), sub });
  } else if (board) {
    tiles.push({ ...tile('temp', 'Board temp', `${degrees(imu.median)}°`), sub: [board, chipText].filter(Boolean).join(', ') });
  }

  const span = startMs === null || !first ? null
    : { from: clock(startMs + tenths(first.start) * 100), to: clock(startMs + lastEnd * 100) };
  return { strokes: strokeList(lengths), span, rests, tiles };
}
