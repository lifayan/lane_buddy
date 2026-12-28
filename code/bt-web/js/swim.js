// The board's `swim` shell commands: the report, collected up to its `swim end` line, and the
// pool length and rest threshold. Line formats are in protocol.js (parseSwimLine, parseSwimRest).
import { parseSwimLine, parseSwimRest } from './protocol.js';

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

/** {position, pool, lengths, end} from `swim report`, parsed by parseSwimLine. Rejects on a
 *  `swim: error` line, on silence before `swim end`, and when lines are missing. */
export async function readSwimReport(shell) {
  const got = (await ask(shell, 'swim report', isKind('end'), swimQuiet)).map(parseSwimLine).filter(Boolean);
  const position = got.find((l) => l.kind === 'position');
  const pool = got.find((l) => l.kind === 'pool');
  const lengths = got.filter((l) => l.kind === 'len');
  const end = got.at(-1);
  if (!position || !pool || lengths.length !== end.lengths || lengths.some((l, i) => l.n !== i + 1)) {
    throw new Error('the report arrived incomplete, refresh again');
  }
  return { position: position.position, pool: pool.metres, lengths, end };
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
