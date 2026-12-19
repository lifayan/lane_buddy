import { test } from 'node:test';
import assert from 'node:assert/strict';
import { cleanLine, isRecReply } from '../js/ble.js';
import { parseStatus } from '../js/protocol.js';
import { isReadDone } from '../js/download.js';

test('cleanLine strips escapes and marks the echo', () => {
  assert.equal(cleanLine('\x1b[1;32mbt_nus:~$ \x1b[mrec info\r'), '$ rec info');
  const s = cleanLine('rec: stored, 10 samples, 104 Hz, 0.1 s, downloaded no\r');
  assert.equal(parseStatus(s).samples, 10);
});

test('echoes never end a reply', () => {
  assert.equal(isRecReply('$ rec info'), false);
  assert.equal(isReadDone('$ rec read 0 4096'), false);
  assert.equal(isReadDone('rec end 0 4096'), true);
  assert.equal(isReadDone('rec: error, recording in progress'), true);
});
