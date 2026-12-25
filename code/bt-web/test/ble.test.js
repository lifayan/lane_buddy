import { test } from 'node:test';
import assert from 'node:assert/strict';
import { isRecReply } from '../js/ble.js';
import { isReadDone } from '../js/download.js';

// cleanLine's cases are in protocol-cases.json (protocol.test.js).

test('echoes never end a reply', () => {
  assert.equal(isRecReply('$ rec info'), false);
  assert.equal(isReadDone('$ rec read 0 4096'), false);
  assert.equal(isReadDone('rec end 0 4096'), true);
  assert.equal(isReadDone('rec: error, recording in progress'), true);
});
