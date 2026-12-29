import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { parseReportTempsLine, parseReportTempLine } from '../js/protocol.js';
import { collectReportTemps, waterTemp } from '../js/report-temps.js';

const cases = JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url)));

for (const c of cases.reportTemps.line) {
  test(`report temps line: ${c.line}`, () => assert.deepEqual(parseReportTempsLine(c.line), c.want));
}

test('report temps line: not taken for the temperature line of report show', () => {
  for (const c of cases.reportTemps.line.filter((l) => l.want)) assert.equal(parseReportTempLine(c.line), null);
});

for (const c of cases.reportTemps.reply) {
  test(`report temps reply: ${c.name}`, () => assert.deepEqual(collectReportTemps(c.lines), c.want));
}

for (const c of cases.waterTemp) {
  test(`water temp: ${c.name}`, () => {
    const readings = c.readings.map(([t, imu]) => ({ t, imu, chip: 31 }));
    const lengths = c.lengths.map(([start, secs]) => ({ start, secs }));
    assert.equal(waterTemp(readings, lengths), c.want);
  });
}
