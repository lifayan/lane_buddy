import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isRecReply, BoardLink } from '../js/ble.js';
import { isReadDone } from '../js/download.js';

// cleanLine's cases are in protocol-cases.json (protocol.test.js).

test('echoes never end a reply', () => {
  assert.equal(isRecReply('$ rec info'), false);
  assert.equal(isReadDone('$ rec read 0 4096'), false);
  assert.equal(isReadDone('rec end 0 4096'), true);
  assert.equal(isReadDone('rec: error, recording in progress'), true);
});

/** A connected link whose writes go nowhere; reply lines are fed with _data. */
function fakeLink() {
  const link = new BoardLink({ addEventListener() {}, gatt: { connected: true } });
  link.rx = { writeValue: async () => {} };
  return link;
}

test('the quiet time can follow what has arrived', async () => {
  const link = fakeLink();
  const reply = link.command('swim report', (l) => l === 'done', (lines) => (lines.includes('slow') ? 1000 : 20));
  await Promise.resolve();
  await Promise.resolve();
  link._data(new TextEncoder().encode('slow\n'));
  setTimeout(() => link._data(new TextEncoder().encode('done\n')), 60);
  assert.deepEqual(await reply, ['slow', 'done']);
  await assert.rejects(link.command('swim report', () => false, () => 10), /no reply to 'swim report'/);
});
