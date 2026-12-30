import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  readReportList, readSavedReport, readReportTemps, deleteReport, setReportPool, setClock, readTemp,
  whenText, tempText, liveTempText, storageWarning, isChanged, SavedReports,
} from '../js/reports.js';
import { readSwimReport } from '../js/swim.js';
import { reportCsv } from '../js/report-csv.js';

/** As in swim.test.js: replies up to the first line isDone accepts, else rejects. */
function shellWith(lines) {
  const sent = [];
  return {
    sent,
    async command(text, isDone) {
      sent.push(text);
      const end = lines.findIndex(isDone);
      if (end < 0) throw new Error(`no reply to '${text}'`);
      return lines.slice(0, end + 1);
    },
  };
}

const R7 = 'report 7: 2026-12-29T09:31:00Z, complete, 2 lengths, 100 m';
const TEMP = 'report temp none';
const BODY = [
  'swim position wrist',
  'swim pool 50 m',
  'swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, 50 m',
  'swim len 2: set 1, 255.6 s, 86.9 s, 80 strokes, full, stops 1, stroke freestyle, 50 m',
];
const END = 'swim end 2 lengths, 2 full, 100 m, dropped 0';

test('report list is collected up to report end', async () => {
  const shell = shellWith(['$ report list', R7, 'report 8: time unknown, incomplete, 1 lengths, pool unset',
    'swim: length 3 done', 'report end 2 reports, full', 'later']);
  const r = await readReportList(shell);
  assert.deepEqual(shell.sent, ['report list']);
  assert.deepEqual(r.reports.map((x) => x.number), [7, 8]);
  assert.equal(r.full, true);
});

test('report list ends on an error line, and a missing line is noticed', async () => {
  await assert.rejects(readReportList(shellWith(['report: error, flash error (-5)'])), /flash error \(-5\)/);
  await assert.rejects(readReportList(shellWith(['report: command not found'])), /command not found/);
  await assert.rejects(readReportList(shellWith([R7, 'report end 2 reports, 3 free'])), /incomplete/);
});

test('report show ends at swim end', async () => {
  const shell = shellWith(['$ report show 7', R7, TEMP, ...BODY, END, 'later']);
  const r = await readSavedReport(shell, 7);
  assert.deepEqual(shell.sent, ['report show 7']);
  assert.equal(r.info.number, 7);
  assert.deepEqual(r.temp, { imu: null, chip: null });
  assert.equal(r.report.position, 'wrist');
  assert.equal(r.report.lengths.length, 2);
  assert.equal(r.report.end.metres, 100);
});

test('an error line ends report show', async () => {
  const changed = shellWith([R7, TEMP, ...BODY.slice(0, 3), 'report: error, report changed, run report show again']);
  await assert.rejects(readSavedReport(changed, 7), (e) => isChanged(e) && /report changed/.test(e.message));
  await assert.rejects(readSavedReport(shellWith(['report: error, no report 9']), 9), /no report 9/);
});

test('report show with a line missing is not shown', async () => {
  await assert.rejects(readSavedReport(shellWith([R7, TEMP, ...BODY.slice(0, 3), END]), 7), /incomplete/);
  await assert.rejects(readSavedReport(shellWith([TEMP, ...BODY, END]), 7), /incomplete/);
});

test('delete and delete all', async () => {
  const one = shellWith(['report 7 deleted']);
  await deleteReport(one, 7);
  assert.deepEqual(one.sent, ['report delete 7']);
  const all = shellWith(['report deleted all']);
  await deleteReport(all, 'all');
  assert.deepEqual(all.sent, ['report delete all']);
  await assert.rejects(deleteReport(shellWith(['report: error, report 7 is in progress']), 7), /in progress/);
});

test('the report pool is set and cleared; a refusal is an error', async () => {
  const set = shellWith(['report 7 pool 25 m']);
  assert.equal(await setReportPool(set, 7, ' 25 '), 25);
  assert.deepEqual(set.sent, ['report pool 7 25']);
  const off = shellWith(['report 7 pool unset']);
  assert.equal(await setReportPool(off, 7, ''), null);
  assert.deepEqual(off.sent, ['report pool 7 off']);
  await assert.rejects(setReportPool(shellWith(['report: error, pool must be 5 to 100 m, or off']), 7, '200'),
    /pool must be/);
  const none = shellWith([]);
  await assert.rejects(setReportPool(none, 7, '50 m'), /number/);
  assert.deepEqual(none.sent, []);
});

test('the clock is set in whole seconds', async () => {
  const shell = shellWith(['$ clock set 1767000000', 'clock 1767000000']);
  await setClock(shell, 1767000000999);
  assert.deepEqual(shell.sent, ['clock set 1767000000']);
  await assert.rejects(setClock(shellWith(['clock: command not found']), 1767000000000), /command not found/);
});

test('the temperature is read; firmware without it gives null', async () => {
  assert.deepEqual(await readTemp(shellWith(['temp imu 24.1 C, chip ? C'])), { imu: 24.1, chip: null });
  assert.equal(await readTemp(shellWith(['temp: command not found'])), null);
});

test('swim report carries whether the swim is saved', async () => {
  const lines = [...BODY.slice(0, 2), 'swim not saved, report storage full', ...BODY.slice(2), END];
  assert.equal((await readSwimReport(shellWith(lines))).saving.state, 'full');
  assert.equal((await readSwimReport(shellWith([...BODY, END]))).saving, null);
});

test('texts', () => {
  assert.equal(whenText(null), 'time unknown');
  assert.equal(whenText('2026-12-29T09:31:00Z'),
    new Date(Date.UTC(2026, 11, 29, 9, 31)).toLocaleString([], { dateStyle: 'medium', timeStyle: 'short' }));
  assert.equal(tempText({ imu: null, chip: null }), 'No temperatures saved.');
  assert.equal(tempText({ imu: { median: 24, start: 27.8, end: 23.6 }, chip: null }),
    'IMU 24.0 °C (start 27.8, end 23.6).');
  assert.equal(storageWarning(true, null), 'Report storage full — delete some reports');
  assert.equal(storageWarning(false, 'full'), 'Report storage full — delete some reports');
  assert.equal(storageWarning(false, 'error'), 'Report not saved (storage error)');
  assert.equal(storageWarning(false, 'saving'), '');
});

/* A connected board whose shell answers each command from replies (a command's lines, up to the
 * one isDone accepts). */
function boardWith(replies) {
  const shell = {
    sent: [],
    async command(text, isDone) {
      shell.sent.push(text);
      const lines = replies[text] ?? [];
      const end = lines.findIndex(isDone);
      if (end < 0) throw new Error(`no reply to '${text}'`);
      return lines.slice(0, end + 1);
    },
  };
  const host = {
    shell, connected: () => true, recording: () => false, title: () => 'XIAO', name: 'XIAO',
    label: () => '', changed() {},
  };
  return new SavedReports(host, 'XIAO');
}

const R8 = 'report 8: 2026-12-29T10:00:00Z, complete, 2 lengths, 100 m';
const SAVED = () => ({
  'report list': [R7, R8, 'report end 2 reports, 240 free'],
  'report show 7': [R7, TEMP, ...BODY, END],
  'report show 8': [R8, TEMP, ...BODY, END],
  'report pool 7 25': ['report 7 pool 25 m'],
});

test('a re-read after Back does not bring the closed report back', async () => {
  const saved = boardWith(SAVED());
  await saved.open(7);
  assert.equal(saved.opened.info.number, 7);
  const saving = saved.savePool('25'); // queued: sets the pool, then reads report 7 again
  saved.show(null);                    // Back
  const opening = saved.open(8);
  await saving;
  assert.equal(saved.opened?.info.number ?? null, null); // not report 7 again
  await opening;
  assert.equal(saved.opened.info.number, 8);
});

test('a pool save says whether the board took the value; a failed re-read keeps the report shown', async () => {
  const replies = SAVED();
  const saved = boardWith(replies);
  await saved.open(7);
  replies['report show 7'] = ['report: error, flash error (-5)'];
  assert.equal(await saved.savePool('25'), true);
  assert.equal(saved.opened.report.pool, 50); // the distances shown are still for 50 m
  assert.equal(saved.error, 'Pool length saved; could not reload the report: flash error (-5).');
  replies['report pool 7 200'] = ['report: error, pool must be 5 to 100 m, or off'];
  assert.equal(await saved.savePool('200'), false);
  assert.equal(saved.error, 'Could not set the pool length: pool must be 5 to 100 m, or off.');
});

test('a changed report stays offered for a reload after Back, only for the wanted report', async () => {
  const replies = SAVED();
  replies['report show 7'] = ['report: error, report changed, run report show again'];
  const saved = boardWith(replies);
  await saved.open(7);
  assert.equal(saved.reloadable, 7);
  saved.show(null);
  assert.equal(saved.reloadable, 7);
  replies['report show 7'] = [R7, TEMP, ...BODY, END];
  await saved.open(7);
  assert.equal(saved.reloadable, 0);
  assert.equal(saved.opened.info.number, 7);
});

/* ---------- report temps ---------- */

const READINGS = ['report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C', 'report temp 2: 30.0 s, imu ? C, chip 33.0 C',
  'report temps end 2'];

test('report temps gives the readings; an error, old firmware or no reply give null', async () => {
  const shell = shellWith(['$ report temps 7', ...READINGS, 'later']);
  assert.deepEqual(await readReportTemps(shell, 7),
    [{ t: 0, imu: 25, chip: 34.2 }, { t: 30, imu: null, chip: 33 }]);
  assert.deepEqual(shell.sent, ['report temps 7']);
  assert.equal(await readReportTemps(shellWith(['report: command not found']), 7), null);
  assert.equal(await readReportTemps(shellWith([READINGS[0], 'report: error, no report 7']), 7), null);
  assert.equal(await readReportTemps(shellWith([READINGS[0], 'report temps end 2']), 7), null);
  assert.equal(await readReportTemps(shellWith([]), 7), null); // the shell gave up waiting
});

test('opening a report reads its temperatures next, in the same queue', async () => {
  const replies = { ...SAVED(), 'report temps 7': READINGS };
  const saved = boardWith(replies);
  await Promise.all([saved.open(7), saved.load()]);
  assert.deepEqual(saved.host.shell.sent, ['report show 7', 'report temps 7', 'report list']);
  assert.equal(saved.opened.readings.length, 2);
  assert.equal(saved.error, '');
});

test('without report temps the report still opens, with no readings and no error', async () => {
  const replies = { ...SAVED(), 'report temps 7': ['report: command not found'] };
  const saved = boardWith(replies);
  await saved.open(7);
  assert.equal(saved.opened.info.number, 7);
  assert.equal(saved.opened.readings, null);
  assert.equal(saved.error, '');
});

test('a report closed while its temperatures are read is not shown', async () => {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS });
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  shell.command = async (text, isDone) => {
    if (text === 'report temps 7') saved.show(null); // Back while the readings come
    return command(text, isDone);
  };
  await saved.open(7);
  assert.equal(saved.opened, null);
});

test('the opened report carries its readings to the CSV, also after a pool save', async () => {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS });
  await saved.open(7);
  assert.match(reportCsv(saved.opened), /\ntime s,imu C,chip C\n0\.0,25\.0,34\.2\n30\.0,,33\.0\n$/);
  await saved.savePool('25');
  assert.equal(saved.opened.readings.length, 2);
});

test('the report shows as soon as report show is read; the readings follow', async () => {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS });
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  let release;
  const held = new Promise((resolve) => { release = resolve; });
  let asked;
  const asking = new Promise((resolve) => { asked = resolve; });
  shell.command = async (text, isDone) => {
    if (text === 'report temps 7') {
      asked();
      await held; // the board still sending its readings
    }
    return command(text, isDone);
  };
  const opening = saved.open(7);
  await asking;
  assert.equal(saved.opened?.info.number, 7);
  assert.equal(saved.opened.readings ?? null, null);
  release();
  await opening;
  assert.equal(saved.opened.readings.length, 2);
});

test('readings that arrive after Back and another report opened are not added to it', async () => {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS, 'report temps 8': ['report: command not found'] });
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  shell.command = async (text, isDone) => {
    if (text === 'report temps 7') { saved.show(null); saved.wanted = 8; }
    return command(text, isDone);
  };
  await saved.open(7);
  assert.equal(saved.opened, null);
});

test('Download waits for readings still on their way', async () => {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS });
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  let release;
  const held = new Promise((resolve) => { release = resolve; });
  let asked;
  const asking = new Promise((resolve) => { asked = resolve; });
  shell.command = async (text, isDone) => {
    if (text === 'report temps 7') { asked(); await held; }
    return command(text, isDone);
  };
  const opening = saved.open(7);
  await asking;
  let got = null;
  const ready = saved.readyToDownload().then((o) => { got = o; });
  await new Promise((resolve) => setTimeout(resolve, 20));
  assert.equal(got, null); // not built from the report without its readings
  release();
  await ready;
  assert.equal(got.readings.length, 2);
  assert.match(reportCsv(got), /time s,imu C,chip C/);
  await opening;
  assert.equal((await saved.readyToDownload()).readings.length, 2); // nothing pending: at once
});

test('a re-read whose report temps fails keeps the readings shown', async () => {
  const replies = { ...SAVED(), 'report temps 7': READINGS };
  const saved = boardWith(replies);
  await saved.open(7);
  replies['report temps 7'] = ['report: error, flash error (-5)'];
  await saved.savePool('25');
  assert.equal(saved.opened.readings.length, 2);
  assert.equal(saved.error, '');
});

test('older firmware answering report temps with its help text is given up on quickly', async () => {
  let quiet = null;
  const shell = {
    async command(text, isDone, q) {
      quiet = q;
      throw new Error(`no reply to '${text}'`);
    },
  };
  assert.equal(await readReportTemps(shell, 7), null);
  assert.equal(typeof quiet, 'function');
  assert.ok(quiet(['report temps 7', 'Subcommands:', '  list    : Saved swim reports']) <= 1000);
  assert.equal(quiet(['report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C']), 10000);
});

/* ---------- tidy-up: clearer report actions ---------- */

/* A board whose `report temps 7` waits until release() is called; asked resolves once it is sent. */
function boardHoldingTemps() {
  const saved = boardWith({ ...SAVED(), 'report temps 7': READINGS });
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  let release;
  const held = new Promise((resolve) => { release = resolve; });
  let asked;
  const asking = new Promise((resolve) => { asked = resolve; });
  shell.command = async (text, isDone) => {
    if (text === 'report temps 7') { asked(); await held; }
    return command(text, isDone);
  };
  return { saved, release, asking };
}

test('Download says it is preparing while the readings come, and a second tap saves nothing more', async () => {
  const { saved, release, asking } = boardHoldingTemps();
  const opening = saved.open(7);
  await asking;
  const files = [];
  const save = (o) => files.push(o);
  const first = saved.download(save);
  assert.equal(saved.preparing, true);
  const second = saved.download(save); // tapped again while waiting
  release();
  await Promise.all([first, second, opening]);
  assert.equal(files.length, 1);
  assert.equal(files[0].readings.length, 2);
  assert.equal(saved.preparing, false);
  await saved.download(save); // nothing on its way: at once, no "preparing"
  assert.equal(files.length, 2);
  assert.equal(saved.preparing, false);
});

test('Back while Download waits for the readings saves nothing', async () => {
  const { saved, release, asking } = boardHoldingTemps();
  const opening = saved.open(7);
  await asking;
  const files = [];
  const downloading = saved.download((o) => files.push(o));
  saved.show(null); // Back
  release();
  await Promise.all([downloading, opening]);
  assert.equal(files.length, 0);
  assert.equal(saved.preparing, false);
});

test('a good pool save or delete followed by a failed re-read says the re-read failed', async () => {
  globalThis.confirm = () => true;
  const replies = SAVED();
  const saved = boardWith(replies);
  await saved.load();
  await saved.open(7);
  replies['report list'] = ['report: error, flash error (-5)'];
  assert.equal(await saved.savePool('25'), true);
  assert.equal(saved.error, 'Pool length saved; could not reload the list: flash error (-5).');
  replies['report show 7'] = ['report: error, flash error (-5)'];
  await saved.savePool('25');
  assert.equal(saved.error, 'Pool length saved; could not reload the report: flash error (-5).');
  replies['report delete 8'] = ['report 8 deleted'];
  await saved.remove(8);
  assert.equal(saved.error, 'Report 8 deleted; could not reload the list: flash error (-5).');
  replies['report delete all'] = ['report deleted all'];
  await saved.removeAll();
  assert.equal(saved.error, 'Reports deleted; could not reload the list: flash error (-5).');
  replies['report delete all'] = ['report: error, flash error (-3)'];
  await saved.removeAll();
  assert.equal(saved.error, 'Could not delete the reports: flash error (-3).'); // the first failure
});

test('the pool is not shown as changed until the re-read confirms it', async () => {
  const replies = SAVED();
  const saved = boardWith(replies);
  await saved.open(7);
  const shell = saved.host.shell;
  const command = shell.command.bind(shell);
  let during = null;
  shell.command = async (text, isDone) => {
    if (text === 'report show 7') during = saved.opened.report.pool;
    return command(text, isDone);
  };
  replies['report show 7'] = ['report: error, flash error (-5)'];
  await saved.savePool('25');
  assert.equal(during, 50); // not patched before the re-read
  assert.equal(saved.opened.report.pool, 50); // the tile agrees with the distances shown
  replies['report show 7'] = [R7, TEMP, BODY[0], 'swim pool 25 m', ...BODY.slice(2), END];
  await saved.savePool('25');
  assert.equal(saved.opened.report.pool, 25);
});

test('a Reload offered for a report that is then deleted goes away', async () => {
  globalThis.confirm = () => true;
  const replies = SAVED();
  replies['report show 7'] = ['report: error, report changed, run report show again'];
  const saved = boardWith(replies);
  await saved.load();
  await saved.open(7);
  assert.equal(saved.reloadable, 7);
  replies['report delete 7'] = ['report 7 deleted'];
  replies['report list'] = [R8, 'report end 1 reports, 241 free'];
  await saved.remove(7);
  assert.equal(saved.reloadable, 0);
  // also when the list shows it gone (deleted elsewhere)
  replies['report list'] = [R7, R8, 'report end 2 reports, 240 free'];
  await saved.open(7);
  assert.equal(saved.reloadable, 7);
  replies['report list'] = [R8, 'report end 1 reports, 241 free'];
  await saved.load();
  assert.equal(saved.reloadable, 0);
});

test('a re-read error that arrives after Back is not shown on the list', async () => {
  const replies = SAVED();
  const saved = boardWith(replies);
  await saved.open(7);
  replies['report show 7'] = ['report: error, flash error (-5)'];
  const saving = saved.savePool('25');
  saved.show(null); // Back while the pool save waits for the board
  await saving;
  assert.equal(saved.error, '');
  const opening = saved.open(7);
  saved.show(null); // Back while it opens
  await opening;
  assert.equal(saved.error, '');
});

test('the storage-error warning clears when a later list shows free space', async () => {
  const saved = boardWith(SAVED());
  saved.setSaving('error');
  assert.equal(saved.warning, 'Report not saved (storage error)');
  await saved.load();
  assert.equal(saved.warning, '');
});

test('a temperature that rounds to minus zero shows as 0.0', () => {
  assert.equal(tempText({ imu: { median: -0.04, start: -0.01, end: 0 }, chip: null }),
    'IMU 0.0 °C (start 0.0, end 0.0).');
  assert.equal(liveTempText({ imu: -0.04, chip: -0.2 }), 'Temperature: IMU 0.0 °C, chip -0.2 °C');
});

test('a good pool save whose report re-read fails offers a reload of that report', async () => {
  const replies = SAVED();
  const saved = boardWith(replies);
  await saved.open(7);
  replies['report show 7'] = ['report: error, flash error (-5)'];
  await saved.savePool('25');
  assert.equal(saved.reloadable, 7);
  replies['report show 7'] = [R7, TEMP, BODY[0], 'swim pool 25 m', ...BODY.slice(2), END];
  await saved.open(saved.reloadable);
  assert.equal(saved.reloadable, 0);
  assert.equal(saved.opened.report.pool, 25);
});
