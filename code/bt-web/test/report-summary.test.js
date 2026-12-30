import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { reportSummary } from '../js/report-summary.js';
import { parseReportTempLine } from '../js/protocol.js';
import { collectReport } from '../js/swim.js';

const cases = JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url)));

for (const c of cases.reportSummary) {
  test(`report summary: ${c.name}`, () => {
    process.env.TZ = c.zone;
    const temps = c.temps === null ? null : parseReportTempLine(c.temps);
    assert.deepEqual(reportSummary(collectReport(c.lines), { startMs: c.startMs, temps, water: c.water ?? null }), c.want);
  });
}
