// The protocol cases live in protocol-cases.json, shared with the Android app's ProtocolTest, so
// a change to the board's formats fails both until both parsers follow.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { crc32, parseDataLine, parseStatus, parseError, parseLiveLine, decodeSamples, parseBattery, parseSwimLine, parseSwimRest, parseLabel, parseLabelError, labelCommand, parseClockLine, parseTempLine, parseReportListLine, parseReportTempLine, parseReportReply, parseSwimSaving, parseRecListLine, parseVersion, firmwareText } from '../js/protocol.js';
import { cleanLine } from '../js/ble.js';

const cases = JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url), 'utf8'));
const enc = (s) => new TextEncoder().encode(s);

function near(got, want, what) {
  assert.equal(got.length, want.length, `${what}: length`);
  want.forEach((w, i) => assert.ok(Math.abs(got[i] - w) <= 1e-6 * Math.max(1, Math.abs(w)), `${what}[${i}]: ${got[i]} vs ${w}`));
}

/** Runs parse(line); a case with "throws" expects that message, else compares with check. */
function run(c, parse, check) {
  if (c.throws) {
    assert.throws(() => parse(c.line), new RegExp(c.throws));
    return;
  }
  const got = parse(c.line);
  if (c.want === null) assert.equal(got, null);
  else check(got, c.want);
}

for (const c of cases.crc32) {
  test(`crc32: "${c.ascii}"`, () => assert.equal(crc32(enc(c.ascii)), parseInt(c.crc, 16)));
}

for (const c of cases.status) {
  test(`status: ${c.line}`, () => run(c, parseStatus, (got, want) => {
    for (const [k, v] of Object.entries(want)) assert.equal(got[k], v, k);
  }));
}

for (const c of cases.error) {
  test(`error: ${c.line}`, () => assert.equal(parseError(c.line), c.want));
}

for (const c of cases.data) {
  test(`data: ${c.line}`, () => run(c, parseDataLine, (got, want) => {
    assert.equal(got.offset, want.offset);
    assert.deepEqual([...got.bytes], want.bytes);
  }));
}

for (const c of cases.live) {
  test(`live: ${c.line}`, () => run(c, parseLiveLine, (got, want) => {
    assert.equal(got.first, want.first);
    assert.equal(got.count, want.count);
    near(got.samples, want.samples, 'samples');
  }));
}

for (const c of cases.decode) {
  test(`decode: ${c.bytes.join(',')}`, () => near(decodeSamples(new Uint8Array(c.bytes)), c.want, 'samples'));
}

for (const c of cases.battery) {
  test(`battery: ${c.line}`, () => run(c, parseBattery, (got, want) => assert.deepEqual(got, want)));
}

for (const c of cases.swimRest) {
  test(`swim rest: ${c.line}`, () => assert.deepEqual(parseSwimRest(c.line), c.want));
}

for (const c of cases.swim) {
  test(`swim: ${c.line}`, () => assert.deepEqual(parseSwimLine(c.line), c.want));
}

for (const c of cases.label) {
  test(`label: ${c.line}`, () => assert.deepEqual(parseLabel(c.line), c.want));
}

for (const c of cases.labelError) {
  test(`labelError: ${c.line}`, () => assert.equal(parseLabelError(c.line), c.want));
}

for (const c of cases.labelCommand) {
  test(`labelCommand: ${JSON.stringify(c.text)}`, () => assert.equal(labelCommand(c.text), c.want));
}

for (const c of cases.version) {
  test(`version: ${c.line}`, () => assert.deepEqual(parseVersion(c.line), c.want));
}

for (const c of cases.versionText) {
  test(`versionText: ${c.line}`, () => assert.equal(firmwareText(c.line), c.want));
}

for (const c of cases.clean) {
  test(`clean: ${JSON.stringify(c.raw)}`, () => assert.equal(cleanLine(c.raw), c.want));
}

for (const c of cases.damaged) {
  test(`damaged: ${c.line}`, () => run(c, parseStatus, (got, want) => {
    for (const [k, v] of Object.entries(want)) assert.equal(got[k], v, k);
  }));
}

const whole = {
  clock: parseClockLine, temp: parseTempLine, reportList: parseReportListLine,
  reportTemp: parseReportTempLine, reportReply: parseReportReply, swimSaving: parseSwimSaving,
  recList: parseRecListLine,
};
for (const [name, parse] of Object.entries(whole)) {
  for (const c of cases[name]) {
    test(`${name}: ${c.line}`, () => assert.deepEqual(parse(c.line), c.want));
  }
}
