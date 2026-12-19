import { test } from 'node:test';
import assert from 'node:assert/strict';
import { magnitudes, bucketMinMax, windowRange, formatTime } from '../js/replay-model.js';

test('magnitudes gives |a| per sample', () => {
  const s = new Float32Array([3, 4, 0, 9, 9, 9, 0, 0, -2, 0, 0, 0]);
  const m = magnitudes(s);
  assert.equal(m.length, 2);
  assert.ok(Math.abs(m[0] - 5) < 1e-6);
  assert.ok(Math.abs(m[1] - 2) < 1e-6);
});

test('bucketMinMax keeps each bucket\'s extremes', () => {
  const v = new Float32Array([1, 5, 2, 8, 3, 0, 4, 4]);
  const r = bucketMinMax(v, 4);
  assert.deepEqual([...r.min], [1, 2, 0, 4]);
  assert.deepEqual([...r.max], [5, 8, 3, 4]);
});

test('bucketMinMax with more buckets than values', () => {
  const r = bucketMinMax(new Float32Array([2, 7]), 4);
  assert.equal(r.min.length, 4);
  assert.deepEqual([...r.max], [2, 2, 7, 7]);
});

test('windowRange ends at the playhead and spans the window', () => {
  assert.deepEqual(windowRange(10, 5, 100, 5000), { start: 501, end: 1001 });
  assert.deepEqual(windowRange(0, 5, 100, 5000), { start: 0, end: 1 });
  assert.deepEqual(windowRange(99, 5, 100, 5000), { start: 4500, end: 5000 });
});

test('formatTime', () => {
  assert.equal(formatTime(0), '0:00.0');
  assert.equal(formatTime(83.04), '1:23.0');
  assert.equal(formatTime(3725.25), '1:02:05.3');
});
