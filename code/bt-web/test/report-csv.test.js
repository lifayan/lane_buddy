import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { reportCsv, reportFileName } from '../js/report-csv.js';
import { parseReportListLine, parseReportTempLine } from '../js/protocol.js';
import { collectReport } from '../js/swim.js';
import { collectReportTemps } from '../js/report-temps.js';

const cases = JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url)));

/** What the card holds after reading these lines: a saved report (with its readings, when the
 *  board listed them), or the live one. */
function read(lines) {
  return {
    info: lines.map(parseReportListLine).find((l) => l?.kind === 'report'),
    temp: lines.map(parseReportTempLine).find(Boolean),
    report: collectReport(lines),
    readings: collectReportTemps(lines),
  };
}

for (const c of cases.reportCsv) {
  test(`report CSV: ${c.name}`, () => {
    process.env.TZ = c.zone;
    const opened = read(c.lines);
    assert.equal(reportCsv(opened), c.csv);
    assert.equal(reportFileName(c.board, c.label, opened, new Date(c.now)), c.file);
  });
}

test('report CSV: a cell with a comma or a quote is quoted', () => {
  const opened = read(cases.reportCsv.at(-1).lines);
  opened.report.lengths[0].stroke = 'a,"b"';
  assert.match(reportCsv(opened), /,0,"a,""b""",,50,\n$/);
});

test('report CSV: a reading that rounds to minus zero is 0.0', () => {
  const opened = read(cases.reportCsv.find((c) => collectReportTemps(c.lines)).lines);
  opened.readings = [{ t: 0, imu: -0.04, chip: -0.0 }];
  assert.match(reportCsv(opened), /\n0\.0,0\.0,0\.0\n$/);
});
