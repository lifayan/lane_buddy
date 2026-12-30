// Pulls a whole recording in checked 4 KiB blocks with `rec read [<number>] <offset> 4096`.
import { parseDataLine, parseError } from './protocol.js';

export const BLOCK = 4096;
const TRIES = 3;
const END = /rec end (\d+) (\d+)$/;

/** True for the line that finishes a `rec read` reply. */
export const isReadDone = (line) => END.test(line.trim()) || parseError(line) !== null;

async function readBlock(shell, offset, want, number) {
  const which = number === null ? '' : `${number} `;
  const lines = await shell.command(`rec read ${which}${offset} ${want}`, isReadDone);
  const got = new Uint8Array(want);
  let n = 0;
  for (const line of lines) {
    const err = parseError(line);
    if (err !== null) throw new Error(err);
    const d = parseDataLine(line); // throws on a bad CRC
    if (d) {
      if (d.offset !== offset + n) throw new Error(`line at ${d.offset}, expected ${offset + n}`);
      if (n + d.bytes.length > want) throw new Error(`more than ${want} bytes`);
      got.set(d.bytes, n);
      n += d.bytes.length;
      continue;
    }
    const m = END.exec(line.trim());
    if (m) {
      if (Number(m[1]) !== offset || Number(m[2]) !== n || n !== want) {
        throw new Error(`end line '${line.trim()}' after ${n} of ${want} bytes`);
      }
      return got;
    }
  }
  throw new Error('reply ended without rec end');
}

/** All totalBytes of sample data as a Uint8Array. shell.command(text, isDone) resolves to the
 *  reply lines up to the one isDone accepts. A failing block is asked for again, up to 3 times;
 *  after that, or on a transport error, rejects with 'download failed at offset <n>: <reason>'.
 *  onProgress gets the fraction done, 0..1. number picks a recording (firmware with `rec list`);
 *  null reads the newest, as older firmware does. */
export async function downloadAll(shell, totalBytes, onProgress, number = null) {
  const out = new Uint8Array(totalBytes);
  let offset = 0;
  while (offset < totalBytes) {
    const want = Math.min(BLOCK, totalBytes - offset);
    let block = null;
    let reason = '';
    for (let attempt = 1; attempt <= TRIES && block === null; attempt++) {
      try {
        block = await readBlock(shell, offset, want, number);
      } catch (e) {
        reason = e.message;
        if (/disconnect|not connected|GATT/i.test(reason)) break; // the link is gone: no retry
      }
    }
    if (block === null) throw new Error(`download failed at offset ${offset}: ${reason}`);
    out.set(block, offset);
    offset += want;
    onProgress(offset / totalBytes);
  }
  return out;
}
