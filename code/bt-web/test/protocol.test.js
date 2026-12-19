import { test } from 'node:test';
import assert from 'node:assert/strict';
import { crc32, parseDataLine, parseStatus, decodeSamples } from '../js/protocol.js';

const enc = (s) => new TextEncoder().encode(s);

test('crc32 matches zlib', () => {
  assert.equal(crc32(enc('123456789')), 0xcbf43926);
  assert.equal(crc32(new Uint8Array(0)), 0);
});

test('parseDataLine decodes offset and bytes', () => {
  const r = parseDataLine('rec data 4096 YWJj 352441c2');
  assert.equal(r.offset, 4096);
  assert.deepEqual([...r.bytes], [...enc('abc')]);
});

test('parseDataLine throws on a wrong CRC', () => {
  assert.throws(() => parseDataLine('rec data 4096 YWJj 352441c3'), /CRC/);
});

test('parseDataLine ignores other lines', () => {
  assert.equal(parseDataLine('rec end 0 3'), null);
  assert.equal(parseDataLine('rec read 0 4096'), null);
});

test('parseStatus: idle', () => {
  const s = parseStatus('rec: idle, 0 samples');
  assert.equal(s.state, 'idle');
  assert.equal(s.samples, 0);
});

test('parseStatus: recording with link', () => {
  const s = parseStatus('rec: recording, 1234 samples, 11.9 s, link 2M, MTU 247, 15 ms');
  assert.equal(s.state, 'recording');
  assert.equal(s.samples, 1234);
  assert.equal(s.seconds, 11.9);
  assert.equal(s.link, '2M, MTU 247, 15 ms');
});

test('parseStatus: stored', () => {
  const s = parseStatus('rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no');
  assert.equal(s.state, 'stored');
  assert.equal(s.samples, 8632);
  assert.equal(s.rateHz, 104);
  assert.equal(s.seconds, 83);
  assert.equal(s.downloaded, false);
  assert.equal(s.dropped, 0);
  assert.equal(s.link, null);
});

test('parseStatus: stored with dropped', () => {
  const s = parseStatus('rec: stored, 100 samples, 52 Hz, 1.9 s, downloaded yes, dropped 3');
  assert.equal(s.downloaded, true);
  assert.equal(s.dropped, 3);
  assert.equal(s.rateHz, 52);
});

test('parseStatus: incomplete, with terminal noise around it', () => {
  const s = parseStatus('\x1b[1;32mrec: stored (incomplete), 812 samples, 104 Hz, link 2M, MTU 247, 30 ms');
  assert.equal(s.state, 'incomplete');
  assert.equal(s.samples, 812);
  assert.equal(s.rateHz, 104);
  assert.equal(s.seconds, null);
  assert.equal(s.link, '2M, MTU 247, 30 ms');
});

test('parseStatus: other lines', () => {
  assert.equal(parseStatus('rec: recording, 104 Hz'), null);
  assert.equal(parseStatus('rec: error, not recording'), null);
  assert.equal(parseStatus('rec info'), null);
});

test('decodeSamples converts to SI units', () => {
  const b = new Uint8Array([0xd5, 0x03, 0x00, 0x00, 0xff, 0x7f, 0x23, 0x06, 0x00, 0x80, 0x00, 0x00]);
  const s = decodeSamples(b);
  const want = [9.81, 0, 327.67, 1.571, -32.768, 0];
  assert.equal(s.length, 6);
  want.forEach((w, i) => assert.ok(Math.abs(s[i] - w) < 1e-6 * Math.max(1, Math.abs(w)), `${i}: ${s[i]}`));
});

test('parseLiveLine gives the first index and the decoded samples', async () => {
  const { parseLiveLine } = await import('../js/protocol.js');
  const b = Buffer.from([0xd5, 0x03, 0, 0, 0xff, 0x7f, 0x23, 0x06, 0x00, 0x80, 0, 0]);
  const crc = (await import('node:zlib')).crc32(b).toString(16).padStart(8, '0');
  const r = parseLiveLine(`rec live 1234 ${b.toString('base64')} ${crc}`);
  assert.equal(r.first, 1234);
  assert.equal(r.count, 1);
  assert.ok(Math.abs(r.samples[0] - 9.81) < 1e-6);
  assert.equal(parseLiveLine(`rec data 1234 ${b.toString('base64')} ${crc}`), null);
  assert.throws(() => parseLiveLine(`rec live 1 ${b.toString('base64')} 00000000`), /CRC/);
});

test('parseLiveLine with no new samples', async () => {
  const { parseLiveLine } = await import('../js/protocol.js');
  const r = parseLiveLine('rec live 50  00000000');
  assert.equal(r.first, 50);
  assert.equal(r.count, 0);
});

test('parseStatus: recording with max and dropped', () => {
  const s = parseStatus('rec: recording, 1234 samples, 11.9 s, max 1392634 samples, dropped 2, link 2M, MTU 247, 30 ms');
  assert.equal(s.state, 'recording');
  assert.equal(s.maxSamples, 1392634);
  assert.equal(s.dropped, 2);
  assert.equal(s.link, '2M, MTU 247, 30 ms');
  assert.equal(parseStatus('rec: idle, 0 samples').maxSamples, null);
});

test('parseStatus ignores fields it does not know', () => {
  const s = parseStatus('rec: recording, 10214 samples, 98.2 s, battery 3.9 V, max 1392634 samples, link 2M, MTU 247, 30 ms');
  assert.equal(s.state, 'recording');
  assert.equal(s.samples, 10214);
  assert.equal(s.seconds, 98.2);
  assert.equal(s.maxSamples, 1392634);
  assert.equal(s.link, '2M, MTU 247, 30 ms');
});

test('parseBattery reads the battery check line', async () => {
  const { parseBattery } = await import('../js/protocol.js');
  assert.deepEqual(parseBattery('[PASS] battery  4.10 V'), { volts: 4.1, ok: true, note: '' });
  assert.deepEqual(parseBattery('[FAIL] battery  2.95 V, low or no battery'), { volts: 2.95, ok: false, note: 'low or no battery' });
  assert.deepEqual(parseBattery('[FAIL] battery  ADC error -5'), { volts: null, ok: false, note: 'ADC error -5' });
  assert.deepEqual(parseBattery('[SKIP] battery  not on this board'), { volts: null, ok: false, note: 'not on this board' });
  assert.equal(parseBattery('[PASS] imu      lsm6ds3tr-c@6a'), null);
});
