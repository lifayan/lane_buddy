import { test } from 'node:test';
import assert from 'node:assert/strict';
import { tempsChart, tempsSectionHtml, readoutText } from '../js/temps-chart.js';

const R = (t, imu, chip) => ({ t, imu, chip });
const READINGS = [R(0, 25, 34.2), R(30, 24, 33.5), R(60, null, 33), R(90, 22, null), R(120, 21.5, 31.8)];
const LENGTHS = [{ start: 20, secs: 30 }, { start: 80, secs: 35.5 }];
const all = (html, re) => [...html.matchAll(re)].map((m) => m[1]);

test('no readings, no section', () => {
  assert.equal(tempsSectionHtml(null, LENGTHS), '');
  assert.equal(tempsSectionHtml([], LENGTHS), '');
});

test('the chart: minutes across, one °C axis for both lines, a gap at each ?', () => {
  const c = tempsChart(READINGS, LENGTHS);
  assert.equal(c.series.length, 2);
  assert.deepEqual(c.series.map((s) => s.key), ['imu', 'chip']);
  // IMU: 0,30 then a gap at 60, then 90,120 → two pieces; chip: 0..60, a gap at 90, then 120
  // alone (a dot, below)
  assert.equal((c.series[0].path.match(/M/g) ?? []).length, 2);
  assert.equal((c.series[1].path.match(/M/g) ?? []).length, 1);
  assert.ok(c.yTicks.length >= 2 && c.yTicks.length <= 7);
  assert.ok(c.yTicks[0].value <= 21.5 && c.yTicks.at(-1).value >= 34.2);
  assert.equal(c.xTicks[0].value, 0); // minutes
  assert.ok(c.xTicks.at(-1).value <= 2);
  assert.equal(c.bands.length, 2);
  const [a, b] = c.bands;
  assert.ok(a.x < a.x + a.width && a.x + a.width <= b.x);
});

test('a lone reading between gaps still shows, as a dot', () => {
  const c = tempsChart(READINGS, LENGTHS);
  assert.equal(c.series[1].dots.length, 1); // chip at 120 s, alone after the gap
  assert.equal(c.series[0].dots.length, 0);
});

test('no lengths, no shading', () => {
  assert.equal(tempsChart(READINGS, []).bands.length, 0);
  assert.doesNotMatch(tempsSectionHtml(READINGS, []), /class="temps-band"/);
});

test('the section: heading, legend with both sensors and the lengths, end labels, the table', () => {
  const html = tempsSectionHtml(READINGS, LENGTHS);
  assert.match(html, /<h3[^>]*>Temperatures<\/h3>/);
  assert.match(html, /<th scope="col">From start<\/th>/);
  assert.match(html, /class="temps-chart" tabindex="0" role="group" aria-label="Temperature chart, use the arrow keys"/);
  assert.match(html, /class="sr temps-live" role="status"/);
  assert.doesNotMatch(html, /class="temps-tip"[^>]*role=/); // the pointer's tooltip is not announced
  assert.deepEqual(all(html, /class="temps-key-name">([^<]*)</g), ['IMU', 'Chip', 'Swim lengths']);
  assert.equal(all(html, /class="temps-band"/g).length, 2);
  assert.match(html, />°C</);
  assert.match(html, />min</);
  // last good value of each line at its end
  assert.match(html, /class="temps-end"[^>]*>IMU 21\.5°</);
  assert.match(html, /class="temps-end"[^>]*>Chip 31\.8°</);
  // the table: a row per reading, ? as a dash, the length a reading falls in
  const rows = all(html, /<tr class="temps-row">(.*?)<\/tr>/g);
  assert.equal(rows.length, 5);
  assert.deepEqual(all(rows[0], /<td>([^<]*)<\/td>/g), ['0:00', '25.0', '34.2', '']);
  assert.deepEqual(all(rows[1], /<td>([^<]*)<\/td>/g), ['0:30', '24.0', '33.5', '1']);
  assert.deepEqual(all(rows[2], /<td>([^<]*)<\/td>/g), ['1:00', '—', '33.0', '']);
  assert.deepEqual(all(rows[3], /<td>([^<]*)<\/td>/g), ['1:30', '22.0', '—', '2']);
  assert.doesNotMatch(html, /NaN|undefined|null/);
});

test('end labels too close together are left to the legend', () => {
  const html = tempsSectionHtml([R(0, 30, 30.1), R(30, 30, 30.1)], []);
  assert.doesNotMatch(html, /class="temps-end"/);
});

test('one sensor with no good reading draws no line and no end label', () => {
  const html = tempsSectionHtml([R(0, null, 30), R(30, null, 31)], []);
  assert.doesNotMatch(html, /temps-line-imu/);
  assert.match(html, /temps-line-chip/);
});

test('the readout, the same words as the app', () => {
  const lengths = [{ n: 3, start: 1100, secs: 60 }];
  assert.equal(readoutText(R(1110, 21.5, 34.2), lengths), 'IMU 21.5 °C, Chip 34.2 °C, +18:30 from start, length 3');
  assert.equal(readoutText(R(30, null, 34.2), lengths), 'IMU —, Chip 34.2 °C, +0:30 from start');
});

test('the readout shows a temperature that rounds to minus zero as 0.0', () => {
  assert.equal(readoutText(R(30, -0.04, -0.0), []), 'IMU 0.0 °C, Chip 0.0 °C, +0:30 from start');
});
