import { test } from 'node:test';
import assert from 'node:assert/strict';
import { downloadAll } from '../js/download.js';
import { crc32 } from '../js/protocol.js';

const b64 = (bytes) => Buffer.from(bytes).toString('base64');
const hex = (n) => n.toString(16).padStart(8, '0');

function dataOf(total) {
  const d = new Uint8Array(total);
  for (let i = 0; i < total; i++) d[i] = (i * 7 + 3) & 0xff;
  return d;
}

/* A fake board: replies to `rec read <off> <len>` with 240-byte lines; hooks can corrupt. */
function fakeShell(data, { corrupt = () => false, fail = () => false } = {}) {
  const requests = [];
  return {
    requests,
    async command(text) {
      const [, , o, l] = text.split(' ');
      const offset = Number(o), len = Number(l);
      requests.push(offset);
      if (fail(offset)) throw new Error('disconnected');
      const lines = [text];
      for (let at = offset; at < offset + len; at += 240) {
        const chunk = data.slice(at, Math.min(at + 240, offset + len));
        let crc = crc32(chunk);
        if (corrupt(offset, requests.filter((r) => r === offset).length)) crc ^= 1;
        lines.push(`rec data ${at} ${b64(chunk)} ${hex(crc)}`);
      }
      lines.push(`rec end ${offset} ${len}`);
      return lines;
    },
  };
}

test('download_reassembles_blocks', async () => {
  const data = dataOf(10000);
  const sh = fakeShell(data);
  let last = 0;
  const got = await downloadAll(sh, 10000, (f) => { last = f; });
  assert.deepEqual(sh.requests, [0, 4096, 8192]);
  assert.deepEqual(Buffer.from(got), Buffer.from(data));
  assert.equal(last, 1);
});

test('download_retries_bad_block', async () => {
  const data = dataOf(10000);
  const sh = fakeShell(data, { corrupt: (off, nth) => off === 4096 && nth === 1 });
  const got = await downloadAll(sh, 10000, () => {});
  assert.deepEqual(Buffer.from(got), Buffer.from(data));
  assert.equal(sh.requests.filter((r) => r === 4096).length, 2);
});

test('download_stops_on_transport_error', async () => {
  const sh = fakeShell(dataOf(10000), { fail: (off) => off === 8192 });
  await assert.rejects(downloadAll(sh, 10000, () => {}), /8192/);
});

test('download_fails_after_three_tries', async () => {
  const sh = fakeShell(dataOf(10000), { corrupt: (off) => off === 0 });
  await assert.rejects(downloadAll(sh, 10000, () => {}), /offset 0: .*CRC/);
  assert.equal(sh.requests.length, 3);
});

test('download_reports_board_error', async () => {
  const sh = { async command() { return ['rec: error, recording in progress']; } };
  await assert.rejects(downloadAll(sh, 100, () => {}), /recording in progress/);
});

test('download_reads_a_numbered_recording', async () => {
  const data = dataOf(5000);
  const sent = [];
  const inner = fakeShell(data);
  const sh = {
    async command(text, isDone) {
      sent.push(text);
      const [, , n, o, l] = text.split(' ');
      assert.equal(n, '8');
      return inner.command(`rec read ${o} ${l}`, isDone);
    },
  };
  const got = await downloadAll(sh, 5000, () => {}, 8);
  assert.deepEqual(sent, ['rec read 8 0 4096', 'rec read 8 4096 904']);
  assert.deepEqual(Buffer.from(got), Buffer.from(data));
});
