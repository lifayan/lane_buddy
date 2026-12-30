import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import {
  showPreparing,
  summaryHtml, headerDate, screenTitle, reportStart, reportGroups, listHtml, screenUpdate,
} from '../js/report-view.js';
import { reportSummary } from '../js/report-summary.js';
import { parseReportTempLine, parseReportListLine } from '../js/protocol.js';
import { collectReport } from '../js/swim.js';

const cases = JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url)));
const named = (name) => cases.reportSummary.find((c) => c.name === name);

function summaryOf(name) {
  const c = named(name);
  process.env.TZ = c.zone;
  const temps = c.temps === null ? null : parseReportTempLine(c.temps);
  const report = collectReport(c.lines);
  return { report, summary: reportSummary(report, { startMs: c.startMs, temps }) };
}

const all = (html, re) => [...html.matchAll(re)].map((m) => m[1]);

test('summary block: ten lengths has the tiles in order with their labels and values', () => {
  const { report, summary } = summaryOf('ten_lengths_freestyle_and_back');
  const html = summaryHtml(summary, { position: report.position });
  assert.deepEqual(all(html, /<dt>([^<]*)<\/dt>/g), [
    'Swim time', 'Elapsed time', 'Distance', 'Avg. pace', 'Lengths', 'Pool length',
    'Sets', 'Total rest', 'Avg. strokes', 'Board temp',
  ]);
  assert.deepEqual(all(html, /class="tile tile-(\w+)"/g),
    ['swim', 'elapsed', 'distance', 'pace', 'lengths', 'pool', 'sets', 'rest', 'strokes', 'temp']);
  assert.deepEqual(all(html, /<span class="tile-value">([^<]*)<\/span>/g),
    ['0:09:51', '0:28:16', '500', '1&#39;58&quot;', '10', '50', '2', '18:25', '22', '21.4°']);
  assert.match(html, /<span class="tile-value">500<\/span> <span class="tile-unit">M<\/span>/);
  assert.match(html, /<span class="tile-unit">\/100m<\/span>/);
  assert.match(html, /<span class="tile-unit">\/length<\/span>/);
  assert.match(html, /class="tile-sub">start 21\.4, end 21\.5, chip 31\.8°</);
  assert.match(html, /Pool swim · wrist/);
  assert.deepEqual(all(html, /<li>([^<]*)<\/li>/g), ['Freestyle (450 m)', 'Backstroke (50 m)']);
  assert.match(html, /class="summary-span">15:13 – 15:41</);
});

test('summary block: no pool shows the stroke names alone and dashes; unknown position', () => {
  const { summary } = summaryOf('no_pool');
  const html = summaryHtml(summary, { position: '?' });
  assert.match(html, /Pool swim · position unknown/);
  assert.ok(all(html, /<li>([^<]*)<\/li>/g).every((s) => !s.includes('(')));
  assert.match(html, /tile-distance"><dt>Distance<\/dt><dd><span class="tile-value">—<\/span><\/dd>/);
});

test('summary block: the live report has no span and no temp tile', () => {
  const { report } = summaryOf('ten_lengths_freestyle_and_back');
  const html = summaryHtml(reportSummary(report), { position: 'head' });
  assert.doesNotMatch(html, /summary-span/);
  assert.doesNotMatch(html, /tile-temp/);
  assert.match(html, /Pool swim · head/);
});

test('summary block: an empty swim shows 0 and dashes, never NaN', () => {
  const { report, summary } = summaryOf('empty_swim');
  const html = summaryHtml(summary, { position: report.position });
  assert.doesNotMatch(html, /NaN|undefined|null/);
  assert.doesNotMatch(html, /<ul/); // no strokes
});

test('header date, title and start time of a saved report', () => {
  process.env.TZ = 'Asia/Shanghai';
  const info = parseReportListLine('report 7: 2026-12-29T09:31:00Z, complete, 12 lengths, 600 m');
  assert.equal(reportStart(info), Date.parse('2026-12-29T09:31:00Z'));
  assert.equal(headerDate(reportStart(info)), 'Tue, 29 Dec');
  assert.equal(screenTitle(info), 'Tue, 29 Dec');
  const unknown = parseReportListLine('report 8: time unknown, incomplete, 1 lengths, 33.3 m');
  assert.equal(reportStart(unknown), null);
  assert.equal(screenTitle(unknown), 'Report 8');
});

const listOf = (lines) => lines.map(parseReportListLine);
const boards = () => [
  { key: 'a', name: 'XIAO-F89D', label: 'left wrist', reports: listOf([
    'report 1: 2026-12-28T09:00:00Z, complete, 10 lengths, 500 m',
    'report 2: 2026-12-29T09:31:00Z, complete, 12 lengths, 600 m',
  ]) },
  { key: 'b', name: 'SWIM-0002', label: '', reports: listOf([
    'report 4: time unknown, incomplete, 1 lengths, pool unset',
  ]) },
];

test('the Reports list groups by board, titled by label or name, newest first', () => {
  const groups = reportGroups(boards());
  assert.deepEqual(groups.map((g) => g.title), ['left wrist', 'SWIM-0002']);
  assert.deepEqual(groups[0].reports.map((r) => r.number), [2, 1]);
  assert.deepEqual(groups[1].reports.map((r) => r.number), [4]);
  assert.equal(reportGroups([{ key: 'c', name: 'X', label: '', reports: null }])[0].reports.length, 0);
});

test('the list shows board headings only with more than one board, and escapes labels', () => {
  process.env.TZ = 'UTC';
  const many = listHtml(reportGroups(boards()));
  assert.deepEqual(all(many, /<h3 class="group-title" id="[^"]*">([^<]*)<\/h3>/g), ['left wrist', 'SWIM-0002']);
  assert.deepEqual(all(many, /data-open="(\d+)"/g), ['2', '1', '4']);
  assert.deepEqual(all(many, /data-board="(\w+)"/g).filter((v, i, a) => a.indexOf(v) === i), ['a', 'b']);
  assert.match(many, /pool unset|–/);

  const one = listHtml(reportGroups(boards().slice(0, 1)));
  assert.match(one, /class="group-title sr"/); // still named for screen readers

  const evil = listHtml(reportGroups([{ key: 'a', name: 'X', label: '<b>&', reports: [] }]));
  assert.doesNotMatch(evil, /<b>&/);
  assert.match(evil, /&lt;b&gt;&amp;/);
});

test('the list locks its buttons when the board is off or busy, and an in-progress delete', () => {
  const [g] = reportGroups([{ ...boards()[0], off: true }]);
  const html = listHtml([g]);
  assert.ok(all(html, /<button([^>]*)>/g).every((b) => b.includes('disabled')));
  const [h] = reportGroups([{ key: 'a', name: 'X', label: '', off: false, reports: listOf([
    'report 9: 2026-12-29T10:00:00Z, in progress, 0 lengths, pool unset',
  ]) }]);
  const live = listHtml([h]);
  assert.match(live, /<button[^>]*data-delete="9"[^>]*disabled/);
  assert.doesNotMatch(live, /<button[^>]*data-open="9"[^>]*disabled/);
});

test('summary block: the temp tile is Water temp only with an estimate', () => {
  const c = named('ten_lengths_freestyle_and_back');
  process.env.TZ = c.zone;
  const temps = parseReportTempLine(c.temps);
  const report = collectReport(c.lines);
  const water = summaryHtml(reportSummary(report, { startMs: c.startMs, temps, water: 21.6 }), report);
  assert.match(water, /tile-temp"><dt>Water temp<\/dt><dd><span class="tile-value">21\.6°<\/span>/);
  assert.match(water, /class="tile-sub">estimated · board median 21\.4°, start 21\.4, end 21\.5, chip 31\.8°</);
  const board = summaryHtml(reportSummary(report, { startMs: c.startMs, temps, water: null }), report);
  assert.match(board, /<dt>Board temp<\/dt>/);
  assert.doesNotMatch(board, /Water temp|estimated/);
});

test('the report screen redraws only what changed: readings arriving leave the pool field alone', () => {
  const report = { pool: 50, lengths: [] };
  const info = { number: 7 };
  const first = { info, temp: null, report, readings: null };
  assert.deepEqual(screenUpdate(null, first), { report: true, pool: true, temps: true });
  const withReadings = { ...first, readings: [{ t: 0, imu: 25, chip: 34 }] };
  assert.deepEqual(screenUpdate(first, withReadings), { report: false, pool: false, temps: true });
  // a re-read after a pool save: a new report with the new pool, the readings kept
  const reread = { ...withReadings, report: { pool: 25, lengths: [] } };
  assert.deepEqual(screenUpdate(withReadings, reread), { report: true, pool: true, temps: false });
  // a re-read with the same pool (the typed text stays), the readings kept
  const again = { ...reread, info: { number: 7 }, report: { pool: 25, lengths: [] } };
  assert.deepEqual(screenUpdate(reread, again), { report: true, pool: false, temps: false });
  // another report
  assert.deepEqual(screenUpdate(again, { ...again, info: { number: 8 } }), { report: true, pool: true, temps: true });
});

test('summary block: a water temp that rounds to minus zero shows as 0.0', () => {
  const c = named('ten_lengths_freestyle_and_back');
  process.env.TZ = c.zone;
  const report = collectReport(c.lines);
  const temps = { imu: { median: -0.04, start: -0.01, end: 0.2 }, chip: null };
  const html = summaryHtml(reportSummary(report, { startMs: c.startMs, temps, water: -0.04 }), report);
  assert.match(html, /<span class="tile-value">0\.0°<\/span>/);
  assert.match(html, /board median 0\.0°, start 0\.0, end 0\.2/);
});

test('Download preparing: the text, and aria-disabled="true" while waiting, gone after', () => {
  const el = () => ({
    attrs: {}, textContent: '', title: '',
    setAttribute(k, v) { this.attrs[k] = String(v); },
    removeAttribute(k) { delete this.attrs[k]; },
  });
  const csv = el();
  const share = el();
  showPreparing(csv, share, true);
  assert.equal(csv.textContent, 'Preparing…');
  assert.equal(csv.attrs['aria-disabled'], 'true');
  assert.equal(share.attrs['aria-disabled'], 'true');
  assert.equal(share.attrs['aria-label'], 'Preparing…');
  showPreparing(csv, share, false);
  assert.equal(csv.textContent, 'Download report');
  assert.equal(share.attrs['aria-label'], 'Download report');
  assert.equal('aria-disabled' in csv.attrs, false);
  assert.equal('aria-disabled' in share.attrs, false);
});
