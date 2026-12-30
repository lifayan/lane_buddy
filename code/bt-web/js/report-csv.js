// A swim report as CSV, live or saved: `key,value` summary lines, an empty line, then one row per
// length, and for a saved report with temperature readings an empty line and one row each. The app's rec/ReportCsv.kt writes the same text; the shared cases are "reportCsv" in
// test/protocol-cases.json.
import { reportRests, restTotal } from './report-summary.js';
import { waterTemp, oneDecimal } from './report-temps.js';

const COLUMNS = ['length', 'set', 'start s', 'time s', 'strokes', 'full', 'stops', 'stroke', 'breaths', 'distance m', 'rest after s'];
const TEMP_COLUMNS = ['time s', 'imu C', 'chip C'];
const decimal = (value) => (value === null ? '' : oneDecimal(value));
const two = (n) => String(n).padStart(2, '0');
const cell = (value) => {
  const text = String(value ?? '');
  return /[",\r\n]/.test(text) ? `"${text.replaceAll('"', '""')}"` : text;
};

/** The local date and time of a Date, or of the board's UTC text. */
function local(time) {
  const at = new Date(time);
  return {
    date: `${at.getFullYear()}-${two(at.getMonth() + 1)}-${two(at.getDate())}`,
    hour: two(at.getHours()),
    minute: two(at.getMinutes()),
  };
}

function sensorRows(name, sensor) {
  if (!sensor) return [];
  return [['temp C', sensor.median], ['temp start C', sensor.start], ['temp end C', sensor.end]]
    .map(([key, value]) => [`${name} ${key}`, decimal(value)]);
}

/** The CSV of {report} as collectReport gives it; a saved report also has {info, temp}, as
 *  readSavedReport gives them, and {readings} as collectReportTemps gives them (null or left out
 *  for firmware without `report temps`). */
export function reportCsv({ info, temp, report, readings }) {
  const { position, pool, lengths, end } = report;
  const rests = reportRests(lengths);
  const restAfter = new Map(rests.map((r) => [r.afterLength, r.seconds.toFixed(1)]));
  const summary = [];
  if (info) {
    const at = info.time === null ? null : local(info.time);
    summary.push(['report', info.number],
      ['date', at ? `${at.date} ${at.hour}:${at.minute}` : 'time unknown'],
      ['status', info.status]);
  }
  summary.push(['position', position], ['pool m', pool ?? 'unset'], ['lengths', end.lengths],
    ['full lengths', end.full], ['distance m', end.metres], ['rest time', restTotal(rests)],
    ['dropped samples', end.dropped]);
  if (end.truncated) summary.push(['truncated', 'yes']);
  if (info && temp) summary.push(...sensorRows('imu', temp.imu), ...sensorRows('chip', temp.chip));
  if (info) summary.push(['water temp C', decimal(waterTemp(readings, lengths))]);
  const rows = lengths.map((l) => [l.n, l.set, l.start.toFixed(1), l.secs.toFixed(1), l.strokes,
    l.full ? 'full' : 'part', l.stops, l.stroke, l.breaths, l.metres, restAfter.get(l.n)]);
  const temps = info && readings?.length
    ? [[], TEMP_COLUMNS, ...readings.map((r) => [r.t.toFixed(1), decimal(r.imu), decimal(r.chip)])]
    : [];
  return [...summary, [], COLUMNS, ...rows, ...temps].map((row) => row.map(cell).join(',')).join('\n') + '\n';
}

/** lanebuddy-<label or board name>-report-<n>-<local start>.csv for a saved report, or
 *  -swim-<local time of the download>.csv for the live one. Only letters, digits, - and _ are
 *  kept; a label with none of them left gives way to the board's name. */
export function reportFileName(board, label, { info }, now = new Date()) {
  const safe = (text) => (text ?? '').replace(/[^A-Za-z0-9_-]+/g, '-').replace(/^-+|-+$/g, '');
  const time = info ? info.time : now;
  const at = time === null ? null : local(time);
  const stamp = at ? `${at.date}-${at.hour}${at.minute}` : 'time-unknown';
  const what = info ? `report-${info.number}` : 'swim';
  return `lanebuddy-${safe(label) || safe(board)}-${what}-${stamp}.csv`;
}

/** Saves the report's CSV as a file, as the recording's download does. */
export function downloadReport(board, label, opened) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([reportCsv(opened)], { type: 'text/csv' }));
  a.download = reportFileName(board, label, opened);
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}
