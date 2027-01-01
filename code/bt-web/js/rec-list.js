// The board's recordings (`rec list`): reading the list, and the texts the card shows for it.
// Firmware with several recordings keeps them in 60 blocks of 21,840 samples; the line formats
// are in protocol.js. No DOM here: board.js shows it.
import { parseRecListLine, parseError } from './protocol.js';

export const BLOCK_SAMPLES = 21840;
export const STORAGE_FULL = 'Storage full: download or delete a recording to record';

const NOT_KNOWN = /command not found|unknown parameter|wrong parameter/; // older firmware's shell

/** "M:SS", or "H:MM:SS" from an hour. */
export const clock = (s) => {
  const t = Math.max(0, Math.round(s));
  const ss = String(t % 60).padStart(2, '0');
  if (t < 3600) return `${Math.floor(t / 60)}:${ss}`;
  return `${Math.floor(t / 3600)}:${String(Math.floor(t / 60) % 60).padStart(2, '0')}:${ss}`;
};

const isListDone = (line) => parseRecListLine(line)?.kind === 'end' || parseError(line) !== null ||
  NOT_KNOWN.test(line) || line.trim() === 'Subcommands:'; // older firmware may print rec's help

/** {recordings, free} from `rec list`, recordings newest first, free the free and reusable
 *  blocks. null for older firmware without the command. Throws the board's error, or when a
 *  line went missing. */
export async function readRecList(shell) {
  const lines = await shell.command('rec list', isListDone);
  const last = lines.at(-1);
  const err = parseError(last);
  if (err !== null) throw new Error(err);
  const end = parseRecListLine(last);
  if (end?.kind !== 'end') return null;
  const recordings = lines.map(parseRecListLine).filter((l) => l?.kind === 'item');
  if (recordings.length !== end.count) throw new Error('the recording list arrived incomplete');
  recordings.sort((a, b) => b.number - a.number);
  return { recordings, free: end.free };
}

/** The recording `rec start … force` deletes, as the board chooses it: the oldest downloaded
 *  one, else the oldest. Never the running one. null when there is none. recordings in any order. */
export function forceVictim(recordings) {
  const done = recordings.filter((r) => r.state !== 'recording').sort((a, b) => a.number - b.number);
  return done.find((r) => r.downloaded) ?? done[0] ?? null;
}

/** "Room for about 2 h 41 min" for this many free blocks at rateHz, or the storage-full text. */
export function roomText(freeBlocks, rateHz) {
  if (freeBlocks <= 0) return STORAGE_FULL;
  const min = Math.floor((freeBlocks * BLOCK_SAMPLES) / rateHz / 60);
  const h = Math.floor(min / 60);
  const room = h ? `${h} h${min % 60 ? ` ${min % 60} min` : ''}` : `${min} min`;
  return `Room for about ${room}`;
}

/** True for a `rec start` error that `force` would get past: storage full, or on older firmware
 *  its one recording not downloaded. */
export const isStorageFull = (err) => !!err && /storage full|not downloaded/.test(err);

/** "recording 7 (4:12, not downloaded)" */
const named = (r) => `recording ${r.number} (${clock(r.seconds)}, ${r.downloaded ? 'downloaded' : 'not downloaded'})`;

/** Start's question before forcing. victim null: older firmware with one recording. A forced
 *  recording keeps forcing at its joins, so it may delete more than the one named. */
export function forcePrompt(title, victim) {
  if (!victim) return `The recording on ${title} has not been downloaded. Record over it?`;
  return `Storage on ${title} is full. Start anyway deletes ${named(victim)}, ` +
    'and older recordings too if this one runs out of room.';
}

const andList = (names) => (names.length < 2 ? names.join('') : `${names.slice(0, -1).join(', ')} and ${names.at(-1)}`);

/** Start all's one question for every board that is full: [{title, victim}]. */
export function startAllPrompt(held) {
  const cancel = '\n\nCancel starts only the other boards.';
  if (held.every((h) => !h.victim)) {
    return `${andList(held.map((h) => h.title))} ${held.length === 1 ? 'has a recording that was' : 'have recordings that were'} ` +
      `not downloaded. Record over and start anyway?${cancel}`;
  }
  const lines = held.map((h) => `${h.title}: ${h.victim ? named(h.victim) : 'its recording that was not downloaded'}`);
  return `Storage is full on ${andList(held.map((h) => h.title))}. Start anyway deletes:\n${lines.join('\n')}\n` +
    `and older recordings too if a recording runs out of room.${cancel}`;
}

/** Delete's question; louder for a recording not downloaded. */
export function deletePrompt(title, r) {
  const what = `ecording ${r.number} (${clock(r.seconds)})`;
  return r.downloaded ? `Delete r${what} from ${title}?`
    : `R${what} on ${title} has not been downloaded. Delete it from the board anyway?`;
}

/** {name, detail} for a row. liveSeconds: the running recording's time from the status poll,
 *  fresher than the list's. */
export function recordingText(r, liveSeconds = null) {
  const name = `Recording ${r.number}`;
  if (r.state === 'recording') return { name, detail: `recording · ${clock(liveSeconds ?? r.seconds)}` };
  const parts = [clock(r.seconds), `${r.rateHz} Hz`, r.downloaded ? 'downloaded' : 'not downloaded'];
  if (r.state === 'incomplete') parts.push('cut off by a reset');
  return { name, detail: parts.join(' · ') };
}

/* ---------- the card's decisions ---------- */

/** The card's one-recording Download CSV and Delete show unless a list is shown: on older
 *  firmware (null), and also while the list is unknown (undefined: not read yet, or the read
 *  failed), since bare `rec read` and `rec erase` act on the newest recording on any firmware. */
export const showsOldButtons = (recList) => !recList;

/** What a forced start would delete, after a fresh `rec list` (readOk false when it failed):
 *  {victim} (null on older firmware, whose question names none) or {error} to refuse the start,
 *  so a recording is never deleted unnamed. */
export function forceChoice(recList, readOk) {
  if (recList === null) return { victim: null };
  if (!readOk || !recList) return { error: 'could not read the list of recordings, so the one a forced start would delete is unknown' };
  const victim = forceVictim(recList.recordings);
  return victim ? { victim } : { error: 'storage full and no recording to delete' };
}

/** The line under the list, {text, full}: the room left at the rate the next recording uses
 *  (the running one's while recording, else pickedRate), free from the status poll when it has
 *  it. Storage full shows (full: true, in red) only when not recording. */
export function roomState(status, recList, pickedRate) {
  const free = status?.free ?? recList.free;
  const running = recList.recordings.find((r) => r.state === 'recording');
  const recording = status?.state === 'recording' || !!running;
  let text;
  if (free <= 0 && recording) text = 'No room left after this recording.';
  else if (free <= 0) text = STORAGE_FULL;
  else text = `${roomText(free, running ? running.rateHz : pickedRate)}.`;
  if (recList.recordings.length === 0) text = `Nothing recorded. ${text}`;
  if (status?.dropped) text += ` ${status.dropped.toLocaleString('en-US')} samples dropped.`;
  return { text, full: free <= 0 && !recording };
}

/** A row's Download CSV is disabled while the card is busy, while the board records (it
 *  answers `rec read` with busy), and when the recording has no samples. */
export const downloadDisabled = (r, { busy, recording }) => busy || recording || r.samples === 0;
