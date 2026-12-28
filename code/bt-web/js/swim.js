// The board's `swim` shell commands: the report, collected up to its `swim end` line, and the
// pool length. Line formats are in protocol.js (parseSwimLine).
import { parseSwimLine } from './protocol.js';

/* "swim: error, <reason>", or the shell's own reply from firmware without the command. */
const FAILED = /^swim: (?:error, (.*)|(command not found))$/;
const RECOMPUTING = /^swim: recomputing \d+ samples$/;
const NUMBER = /^\d+(\.\d+)?$/;

const isEndOf = (kind) => (line) => parseSwimLine(line)?.kind === kind || FAILED.test(line);

/* The reply lines, or the board's error thrown. */
async function ask(shell, text, kind, quiet) {
  const lines = await shell.command(text, isEndOf(kind), quiet);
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

/** {position, pool, lengths, end} from `swim report`, parsed by parseSwimLine. Rejects on a
 *  `swim: error` line, on silence before `swim end`, and when lines are missing. */
export async function readSwimReport(shell) {
  const got = (await ask(shell, 'swim report', 'end', swimQuiet)).map(parseSwimLine).filter(Boolean);
  const position = got.find((l) => l.kind === 'position');
  const pool = got.find((l) => l.kind === 'pool');
  const lengths = got.filter((l) => l.kind === 'len');
  const end = got.at(-1);
  if (!position || !pool || lengths.length !== end.lengths || lengths.some((l, i) => l.n !== i + 1)) {
    throw new Error('the report arrived incomplete, refresh again');
  }
  return { position: position.position, pool: pool.metres, lengths, end };
}

/** Asks the board's pool length, or with text sets it first ('' forgets it). Resolves to the
 *  metres the board holds, null when unset. */
export async function swimPool(shell, text) {
  let cmd = 'swim pool';
  if (text !== undefined) {
    const value = text.trim();
    if (value && !NUMBER.test(value)) throw new Error('the pool length must be a number of metres');
    cmd += ` ${value || 'off'}`;
  }
  const lines = await ask(shell, cmd, 'pool');
  return parseSwimLine(lines.at(-1)).metres;
}
