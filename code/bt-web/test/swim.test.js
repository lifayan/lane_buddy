import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readSwimReport, swimPool, swimRest, swimQuiet, positionNote, tableRows, collectReport } from '../js/swim.js';

/** A shell that answers each command with the given lines, as BoardLink.command would: the
 *  lines up to the first one isDone accepts, else it rejects. */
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

const LEN1 = 'swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, 50 m';
const LEN2 = 'swim len 2: set 1, 255.6 s, 86.9 s, 80 strokes, full, stops 1, stroke freestyle, 50 m';
const END = 'swim end 2 lengths, 2 full, 100 m, dropped 0';
const HEAD = ['$ swim report', 'swim position wrist', 'swim pool 50 m'];

test('a report is collected up to swim end', async () => {
  const shell = shellWith([...HEAD.slice(0, 1), 'swim: recomputing 1000 samples', 'swim: recomputed in 1.0 s',
    ...HEAD.slice(1), LEN1, 'swim: length 3 done', LEN2, END, 'later']);
  const r = await readSwimReport(shell);
  assert.deepEqual(shell.sent, ['swim report']);
  assert.equal(r.position, 'wrist');
  assert.equal(r.pool, 50);
  assert.deepEqual(r.lengths.map((l) => l.n), [1, 2]);
  assert.equal(r.end.metres, 100);
});

test('an error line ends the collection with its text', async () => {
  const shell = shellWith([...HEAD, LEN1, 'swim: error, analysis restarted, run swim report again']);
  await assert.rejects(readSwimReport(shell), /analysis restarted, run swim report again/);
});

test('firmware without the swim command says so', async () => {
  await assert.rejects(readSwimReport(shellWith(['swim: command not found'])), /command not found/);
});

test('a report without swim end is not a report', async () => {
  await assert.rejects(readSwimReport(shellWith([...HEAD, LEN1])), /no reply/);
});

test('a report with a line missing is not shown as complete', async () => {
  await assert.rejects(readSwimReport(shellWith([...HEAD, LEN2, END])), /incomplete/);
  await assert.rejects(readSwimReport(shellWith([...HEAD, LEN1, END])), /incomplete/);
  await assert.rejects(readSwimReport(shellWith(['swim position wrist', LEN1, LEN2, END])), /incomplete/);
});

test('the pool is asked, set and cleared', async () => {
  const set = shellWith(['$ swim pool 25', 'swim pool 25 m']);
  assert.equal(await swimPool(set, '25'), 25);
  assert.deepEqual(set.sent, ['swim pool 25']);
  const off = shellWith(['swim pool unset']);
  assert.equal(await swimPool(off, ''), null);
  assert.deepEqual(off.sent, ['swim pool off']);
  const ask = shellWith(['swim pool 33.3 m']);
  assert.equal(await swimPool(ask), 33.3);
  assert.deepEqual(ask.sent, ['swim pool']);
});

test('a pool the board refuses, or that is not a number, is an error', async () => {
  await assert.rejects(swimPool(shellWith(['swim: error, pool must be 5 to 100 m, or off']), '200'),
    /pool must be 5 to 100 m, or off/);
  const shell = shellWith([]);
  await assert.rejects(swimPool(shell, '50 m'), /number/);
  assert.deepEqual(shell.sent, []);
});

test('the rest threshold is asked, set and put back to the default', async () => {
  const set = shellWith(['$ swim rest 20.5', 'swim rest 20.5 s']);
  assert.equal(await swimRest(set, ' 20.5 '), 20.5);
  assert.deepEqual(set.sent, ['swim rest 20.5']);
  const cleared = shellWith(['swim rest 15 s']);
  assert.equal(await swimRest(cleared, ''), 15);
  assert.deepEqual(cleared.sent, ['swim rest default']);
  const ask = shellWith(['swim rest 25 s']);
  assert.equal(await swimRest(ask), 25);
  assert.deepEqual(ask.sent, ['swim rest']);
});

test('a rest threshold the board refuses, or that is not a number, is an error', async () => {
  await assert.rejects(swimRest(shellWith(['swim: error, rest must be 10 to 25 s, or default']), '5'),
    /rest must be 10 to 25 s, or default/);
  const shell = shellWith([]);
  await assert.rejects(swimRest(shell, '20 s'), /number/);
  assert.deepEqual(shell.sent, []);
});

test('the wait is long only while the board recomputes', () => {
  assert.ok(swimQuiet([]) <= 15000);
  assert.ok(swimQuiet(['swim: recomputing 374000 samples']) >= 300000);
  assert.ok(swimQuiet(['swim: recomputing 374000 samples', 'swim: recomputed in 90.0 s']) <= 15000);
});

test('a head report says head counting is experimental; others say nothing', () => {
  assert.equal(positionNote('head'), 'Head position: experimental, counts may be off.');
  assert.equal(positionNote('wrist'), '');
  assert.equal(positionNote('?'), '');
});

test('the table has a rest row wherever the set changes', () => {
  const report = collectReport([
    'swim position wrist', 'swim pool 50 m',
    'swim len 1: set 1, 0.0 s, 60.0 s, 20 strokes, full, stops 0, stroke freestyle, 50 m',
    'swim len 2: set 2, 3785.5 s, 60.0 s, 20 strokes, full, stops 0, stroke freestyle, 50 m',
    'swim len 3: set 2, 3850.0 s, 60.0 s, 20 strokes, full, stops 0, stroke freestyle, 50 m',
    'swim len 4: set 3, 3975.0 s, 60.0 s, 20 strokes, full, stops 0, stroke freestyle, 50 m',
    'swim end 4 lengths, 4 full, 200 m, dropped 0',
  ]);
  const rows = tableRows(report);
  assert.deepEqual(rows.map((r) => (r.rest ?? r.cells[0])), [1, 'Rest 1:02:06', 2, 3, 'Rest 1:05', 4]);
  assert.deepEqual(rows[0].cells, [1, 1, 'freestyle', '60.0 s', 20, 'full', 0, '50 m']);
  assert.deepEqual(tableRows({ ...report, lengths: [] }), []);
});
