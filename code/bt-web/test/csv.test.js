import { test } from 'node:test';
import assert from 'node:assert/strict';
import { toCsv, parseCsv, fileName } from '../js/csv.js';

const meta = { board: 'XIAO-EAEA', rateHz: 104, samples: 3, durationS: 0.03, firmware: 'bringup' };
const samples = new Float32Array([
  9.81, 0, 0.12, 0.001, -0.002, 0.003,
  9.8, 0.05, -0.1, 1.571, -32.768, 0,
  -9.81, 327.67, 0, 0, 0, 0.5,
]);

test('toCsv writes the comment header and column names', () => {
  const lines = toCsv(meta, samples).split('\n');
  assert.equal(lines[0], '# board XIAO-EAEA');
  assert.equal(lines[1], '# rate_hz 104');
  assert.ok(lines.includes('t_s,ax,ay,az,gx,gy,gz'));
});

test('t_s follows the measured duration', () => {
  const lines = toCsv(meta, samples).split('\n').filter((l) => /^\d/.test(l));
  assert.equal(lines.length, 3);
  assert.equal(lines[2].split(',')[0], '0.0200');
});

test('round trip', () => {
  const r = parseCsv(toCsv(meta, samples));
  assert.deepEqual(r.meta, meta);
  assert.equal(r.samples.length, samples.length);
  samples.forEach((v, i) => assert.ok(Math.abs(r.samples[i] - v) < 5e-5, `${i}`));
});

test('parseCsv rejects other files', () => {
  assert.throws(() => parseCsv('a,b,c\n1,2,3\n'), /not a lapbuddy recording/);
  assert.throws(() => parseCsv(''), /not a lapbuddy recording/);
});

test('a label is written and read back', () => {
  const m = { ...meta, label: 'left wrist' };
  const text = toCsv(m, samples);
  assert.ok(text.split('\n').includes('# label left wrist'));
  assert.deepEqual(parseCsv(text).meta, m);
});

test('no label line when the label is empty', () => {
  assert.ok(!toCsv({ ...meta, label: '' }, samples).includes('# label'));
  assert.ok(!('label' in parseCsv(toCsv(meta, samples)).meta));
});

test('fileName joins board, label and time, safe for any filesystem', () => {
  const at = new Date('2026-12-20T05:01:47.123Z');
  assert.equal(fileName('XIAO-F89D', '', at), 'XIAO-F89D_2026-12-20T05-01-47.csv');
  assert.equal(fileName('XIAO-F89D', 'Left wrist', at), 'XIAO-F89D_Left-wrist_2026-12-20T05-01-47.csv');
  assert.equal(fileName('XIAO-F89D', ' a/b:c*?  ', at), 'XIAO-F89D_a-b-c_2026-12-20T05-01-47.csv');
  assert.equal(fileName('XIAO-F89D', '小明', at), 'XIAO-F89D_小明_2026-12-20T05-01-47.csv');
});

test('fileName carries the recording number when given', () => {
  const at = new Date('2026-12-20T05:01:47.123Z');
  assert.equal(fileName('XIAO-7D74', 'head', at, 8), 'XIAO-7D74_head_r8_2026-12-20T05-01-47.csv');
  assert.equal(fileName('XIAO-7D74', '', at, 12), 'XIAO-7D74_r12_2026-12-20T05-01-47.csv');
  assert.equal(fileName('XIAO-7D74', 'head', at, null), 'XIAO-7D74_head_2026-12-20T05-01-47.csv');
});
