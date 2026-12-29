// The board's `swim` shell commands: the report, collected up to its `swim end` line, and the
// pool length and rest threshold. Line formats are in protocol.js (parseSwimLine, parseSwimRest).
import { parseSwimLine, parseSwimRest, parseSwimSaving } from './protocol.js';
import { reportRests } from './report-summary.js';

/* "swim: error, <reason>", or the shell's own reply from firmware without the command. */
const FAILED = /^swim: (?:error, (.*)|(command not found))$/;
const RECOMPUTING = /^swim: recomputing \d+ samples$/;
const NUMBER = /^\d+(\.\d+)?$/;

const isKind = (kind) => (line) => parseSwimLine(line)?.kind === kind;

/* The reply lines, or the board's error thrown. */
async function ask(shell, text, isLast, quiet) {
  const lines = await shell.command(text, (line) => isLast(line) || FAILED.test(line), quiet);
  const failed = FAILED.exec(lines.at(-1));
  if (failed) throw new Error(failed[1] ?? failed[2]);
  return lines;
}

/** How long (ms) the report may stay silent. A recompute from the flash prints nothing between
 *  its first line and its last and can take minutes; a lost link ends the wait by itself. */
export const swimQuiet = (lines) => (RECOMPUTING.test(lines.at(-1) ?? '') ? 600000 : 10000);

/** The warning a report of this position carries: head counting is not tuned yet. */
export const positionNote = (position) =>
  position === 'head' ? 'Head position: experimental, counts may be off.' : '';

/** {position, pool, lengths, end} from the swim lines among these, null when some are missing. */
export function collectReport(lines) {
  const got = lines.map(parseSwimLine).filter(Boolean);
  const position = got.find((l) => l.kind === 'position');
  const pool = got.find((l) => l.kind === 'pool');
  const lengths = got.filter((l) => l.kind === 'len');
  const end = got.at(-1);
  if (!position || !pool || end?.kind !== 'end' || lengths.length !== end.lengths ||
      lengths.some((l, i) => l.n !== i + 1)) {
    return null;
  }
  return { position: position.position, pool: pool.metres, lengths, end };
}

/** {position, pool, lengths, end, saving} from `swim report`; saving as parseSwimSaving gives it,
 *  null without that line. Rejects on a `swim: error` line, on silence before `swim end`, and
 *  when lines are missing. */
export async function readSwimReport(shell) {
  const lines = await ask(shell, 'swim report', isKind('end'), swimQuiet);
  const report = collectReport(lines);
  if (!report) throw new Error('the report arrived incomplete, refresh again');
  return { ...report, saving: lines.map(parseSwimSaving).find(Boolean) ?? null };
}

/** The line above a report's table; readAt, when given, is the time it was read. */
export function reportSummary({ position, end }, readAt) {
  let text = `${end.lengths} ${end.lengths === 1 ? 'length' : 'lengths'}, ${end.full} full`;
  if (end.metres !== null) text += `, ${end.metres.toLocaleString('en-US')} m`;
  text += readAt ? `, read at ${readAt}.` : '.';
  if (end.dropped) text += ` ${end.dropped.toLocaleString('en-US')} samples dropped.`;
  if (end.truncated) text += ' The report is truncated: some lengths may be missing or wrong.';
  if (positionNote(position)) text += ` ${positionNote(position)}`;
  return text;
}

/* The table's columns: title and value of a length. */
const columnsFor = (position) => [
  ['Length', (l) => l.n],
  ['Set', (l) => l.set],
  ['Stroke', (l) => l.stroke],
  ['Time', (l) => `${l.secs.toFixed(1)} s`],
  ['Strokes', (l) => l.strokes],
  ['Full/part', (l) => (l.full ? 'full' : 'part')],
  ['Stops', (l) => l.stops],
  ...(position === 'head' ? [['Breaths', (l) => l.breaths ?? '–']] : []),
  ['Distance', (l) => (l.metres === null ? '–' : `${l.metres} m`)],
];

/** The table's rows: {cells} per length, and {rest: 'Rest 1:05'} wherever the set changes. */
export function tableRows({ position, lengths }) {
  const columns = columnsFor(position);
  const rests = new Map(reportRests(lengths).map((r) => [r.afterLength, r.text]));
  return lengths.flatMap((l) => {
    const row = { cells: columns.map(([, value]) => value(l)) };
    return rests.has(l.n) ? [row, { rest: `Rest ${rests.get(l.n)}` }] : [row];
  });
}

/** Fills a report table's header row and body: one row per length, a rest row between sets. */
export function fillReportTable(headRow, body, report) {
  const columns = columnsFor(report.position);
  const cell = (tag, text) => {
    const el = document.createElement(tag);
    el.textContent = text;
    return el;
  };
  headRow.replaceChildren(...columns.map(([title]) => cell('th', title)));
  body.replaceChildren(...tableRows(report).map((r) => {
    const row = document.createElement('tr');
    if (r.rest) { // a full-width muted row between sets
      row.className = 'rest-row';
      const td = cell('td', r.rest);
      td.colSpan = columns.length;
      row.append(td);
    } else {
      row.append(...r.cells.map((text) => cell('td', text)));
    }
    return row;
  }));
}

/* The command that asks a setting, or with text sets it first ('' sends empty). */
function setting(cmd, text, empty, notANumber) {
  if (text === undefined) return cmd;
  const value = text.trim();
  if (value && !NUMBER.test(value)) throw new Error(notANumber);
  return `${cmd} ${value || empty}`;
}

/** Asks the board's pool length, or with text sets it first ('' forgets it). Resolves to the
 *  metres the board holds, null when unset. */
export async function swimPool(shell, text) {
  const cmd = setting('swim pool', text, 'off', 'the pool length must be a number of metres');
  const lines = await ask(shell, cmd, isKind('pool'));
  return parseSwimLine(lines.at(-1)).metres;
}

/** As swimPool for the rest threshold, in seconds; '' puts back the board's default. */
export async function swimRest(shell, text) {
  const cmd = setting('swim rest', text, 'default', 'the rest time must be a number of seconds');
  const lines = await ask(shell, cmd, (line) => parseSwimRest(line) !== null);
  return parseSwimRest(lines.at(-1)).seconds;
}
