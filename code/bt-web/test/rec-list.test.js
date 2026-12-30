import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  readRecList, forceVictim, roomText, STORAGE_FULL, isStorageFull, forcePrompt, deletePrompt,
  recordingText, startAllPrompt, showsOldButtons, forceChoice, roomState, downloadDisabled,
} from '../js/rec-list.js';

/** Replies up to the first line isDone accepts, else rejects as the link does on silence. */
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

const ITEMS = [
  'rec item 3: stored, 23100 samples, 104 Hz, 222.1 s, downloaded yes, blocks 2',
  'rec item 4: stored (incomplete), 21840 samples, 104 Hz, 210.0 s, downloaded no, blocks 2',
  'rec item 5: recording, 1234 samples, 104 Hz, 11.9 s, downloaded no, blocks 1',
];

test('rec list is read up to its end line, newest first', async () => {
  const shell = shellWith(['$ rec list', ...ITEMS, 'rec list end 3, free 55 of 60 blocks', 'later']);
  const r = await readRecList(shell);
  assert.deepEqual(shell.sent, ['rec list']);
  assert.deepEqual(r.recordings.map((x) => x.number), [5, 4, 3]);
  assert.equal(r.free, 55);
  assert.equal(r.recordings[1].state, 'incomplete');
});

test('a console line in the middle of the list is skipped', async () => {
  const shell = shellWith([ITEMS[0], 'rec: stopped, still for 10 min', ITEMS[1], 'rec list end 2, free 56 of 60 blocks']);
  const r = await readRecList(shell);
  assert.deepEqual(r.recordings.map((x) => x.number), [4, 3]);
});

test('an empty board lists nothing', async () => {
  const r = await readRecList(shellWith(['rec list end 0, free 60 of 60 blocks']));
  assert.deepEqual(r, { recordings: [], free: 60 });
});

test('a list missing a line is refused', async () => {
  const shell = shellWith([ITEMS[0], 'rec list end 2, free 56 of 60 blocks']);
  await assert.rejects(readRecList(shell), /incomplete/);
});

test('the board\'s error is thrown', async () => {
  await assert.rejects(readRecList(shellWith(['rec: error, flash error'])), /flash error/);
});

test('older firmware without rec list gives null', async () => {
  assert.equal(await readRecList(shellWith(['rec: command not found'])), null);
  assert.equal(await readRecList(shellWith(['rec: wrong parameter count'])), null);
  assert.equal(await readRecList(shellWith(['rec: unknown parameter: list'])), null);
  // or the rec help text, without waiting for the link to time out
  const help = ['rec - Motion recorder: rec [info|start|stop|read|erase|live]', 'Subcommands:',
    '  info   : Recording status'];
  assert.equal(await readRecList(shellWith(help)), null);
});

test('force takes the oldest downloaded recording first', () => {
  const list = [
    { number: 9, state: 'recording', downloaded: false },
    { number: 8, state: 'stored', downloaded: true },
    { number: 7, state: 'stored', downloaded: false },
    { number: 6, state: 'stored', downloaded: true },
  ];
  assert.equal(forceVictim(list).number, 6);
});

test('force takes the oldest recording when none is downloaded, never the running one', () => {
  const list = [
    { number: 12, state: 'stored', downloaded: false },
    { number: 11, state: 'incomplete', downloaded: false },
    { number: 10, state: 'stored', downloaded: false },
  ];
  assert.equal(forceVictim(list).number, 10);
  assert.equal(forceVictim([{ number: 2, state: 'recording', downloaded: false }]), null);
  assert.equal(forceVictim([]), null);
});

test('room is free blocks of 21,840 samples at the rate', () => {
  assert.equal(roomText(60, 104), 'Room for about 3 h 30 min');
  assert.equal(roomText(46, 104), 'Room for about 2 h 41 min'); // 9660 s
  assert.equal(roomText(1, 104), 'Room for about 3 min');
  assert.equal(roomText(1, 52), 'Room for about 7 min');
  assert.equal(roomText(17, 104), 'Room for about 59 min');
  assert.equal(roomText(0, 104), STORAGE_FULL);
});

test('storage full message', () => {
  assert.equal(STORAGE_FULL, 'Storage full: download or delete a recording to record');
});

test('start errors that a force would get past', () => {
  assert.equal(isStorageFull('storage full (rec start force)'), true);
  assert.equal(isStorageFull('recording not downloaded (rec start force)'), true); // older firmware
  assert.equal(isStorageFull('already recording'), false);
  assert.equal(isStorageFull(null), false);
});

test('the force prompt names the recording it deletes', () => {
  const t = forcePrompt('XIAO-7D74 (head)', { number: 7, state: 'stored', seconds: 252, rateHz: 104, downloaded: false });
  assert.match(t, /^Storage on XIAO-7D74 \(head\) is full\./);
  assert.match(t, /recording 7 \(4:12, not downloaded\)/);
  assert.match(forcePrompt('X', { number: 3, state: 'stored', seconds: 60, rateHz: 104, downloaded: true }), /recording 3 \(1:00, downloaded\)/);
  // a forced recording keeps forcing at its joins, so it may take more than the one named
  assert.equal(t, 'Storage on XIAO-7D74 (head) is full. Start anyway deletes recording 7 (4:12, not downloaded), ' +
    'and older recordings too if this one runs out of room.');
  // older firmware, or a list that could not be read
  assert.match(forcePrompt('X', null), /has not been downloaded\. Record over it\?/);
});

test('delete asks first, louder for a recording not downloaded', () => {
  assert.equal(deletePrompt('X', { number: 8, seconds: 2246, downloaded: true }), 'Delete recording 8 (37:26) from X?');
  assert.equal(deletePrompt('X', { number: 7, seconds: 252, downloaded: false }),
    'Recording 7 (4:12) on X has not been downloaded. Delete it from the board anyway?');
});

test('each row shows number, length, rate and downloaded', () => {
  assert.deepEqual(recordingText({ number: 8, state: 'stored', seconds: 2246, rateHz: 104, downloaded: true }),
    { name: 'Recording 8', detail: '37:26 · 104 Hz · downloaded' });
  assert.deepEqual(recordingText({ number: 7, state: 'stored', seconds: 252, rateHz: 52, downloaded: false }),
    { name: 'Recording 7', detail: '4:12 · 52 Hz · not downloaded' });
  assert.deepEqual(recordingText({ number: 4, state: 'incomplete', seconds: 210, rateHz: 104, downloaded: false }),
    { name: 'Recording 4', detail: '3:30 · 104 Hz · not downloaded · cut off by a reset' });
  // the running one shows the time so far, from the 1 s status poll when there is one
  assert.deepEqual(recordingText({ number: 9, state: 'recording', seconds: 11.9, rateHz: 104, downloaded: false }, 760),
    { name: 'Recording 9', detail: 'recording · 12:40' });
  assert.deepEqual(recordingText({ number: 9, state: 'recording', seconds: 11.9, rateHz: 104, downloaded: false }),
    { name: 'Recording 9', detail: 'recording · 0:12' });
  assert.equal(recordingText({ number: 1, state: 'stored', seconds: 3725, rateHz: 104, downloaded: true }).detail,
    '1:02:05 · 104 Hz · downloaded');
});

test('start all asks once, naming each board\'s recording', () => {
  const t = startAllPrompt([
    { title: 'XIAO-A (head)', victim: { number: 7, seconds: 252, downloaded: false } },
    { title: 'XIAO-B', victim: { number: 3, seconds: 60, downloaded: false } },
  ]);
  assert.match(t, /^Storage is full on XIAO-A \(head\) and XIAO-B\./);
  assert.match(t, /XIAO-A \(head\): recording 7 \(4:12, not downloaded\)/);
  assert.match(t, /XIAO-B: recording 3 \(1:00, not downloaded\)/);
  assert.match(t, /^Storage is full on XIAO-A \(head\) and XIAO-B\. Start anyway deletes:\n/);
  assert.match(t, /\nand older recordings too if a recording runs out of room\.\n\nCancel/);
  assert.match(t, /Cancel starts only the other boards\.$/);
  // a board without the list (older firmware) keeps the old words
  assert.match(startAllPrompt([{ title: 'OLD', victim: null }]),
    /^OLD has a recording that was not downloaded\. Record over and start anyway\?/);
});

const LIST = {
  free: 0,
  recordings: [
    { number: 9, state: 'stored', samples: 10, rateHz: 52, seconds: 60, downloaded: false },
    { number: 8, state: 'stored', samples: 10, rateHz: 104, seconds: 252, downloaded: false },
  ],
};

test('the old buttons show unless a list is shown', () => {
  assert.equal(showsOldButtons(null), true);      // older firmware
  assert.equal(showsOldButtons(undefined), true); // not read yet, or the read failed
  assert.equal(showsOldButtons(LIST), false);
  assert.equal(showsOldButtons({ free: 60, recordings: [] }), false);
});

test('force: a fresh list names the victim', () => {
  assert.deepEqual(forceChoice(LIST, true), { victim: LIST.recordings[1] });
});

test('force: older firmware keeps the old question, with no victim', () => {
  assert.deepEqual(forceChoice(null, true), { victim: null });
  assert.deepEqual(forceChoice(null, false), { victim: null });
});

test('force: a failed list read refuses, even with an older list in hand', () => {
  assert.match(forceChoice(LIST, false).error, /could not read the list of recordings/);
  assert.match(forceChoice(undefined, false).error, /could not read the list of recordings/);
  assert.match(forceChoice(undefined, true).error, /could not read the list of recordings/);
});

test('force: nothing to delete refuses', () => {
  const running = { free: 0, recordings: [{ number: 3, state: 'recording', samples: 5, rateHz: 104, seconds: 1, downloaded: false }] };
  assert.match(forceChoice(running, true).error, /no recording/);
});

test('room: free from the status poll when it has one, else the list', () => {
  const list = { free: 10, recordings: [] };
  assert.equal(roomState({ state: 'idle', free: 46, dropped: 0 }, list, 104).text, 'Nothing recorded. Room for about 2 h 41 min.');
  assert.equal(roomState({ state: 'idle', free: null, dropped: 0 }, list, 104).text, 'Nothing recorded. Room for about 35 min.');
});

test('room: the picked rate on an idle board, the running one while recording', () => {
  const list = { free: 1, recordings: [{ number: 2, state: 'stored', samples: 5, rateHz: 104, seconds: 1, downloaded: true }] };
  assert.equal(roomState({ state: 'stored', free: 1, dropped: 0 }, list, 104).text, 'Room for about 3 min.');
  assert.equal(roomState({ state: 'stored', free: 1, dropped: 0 }, list, 52).text, 'Room for about 7 min.');
  const rec = { free: 1, recordings: [{ number: 3, state: 'recording', samples: 5, rateHz: 52, seconds: 1, downloaded: false }] };
  assert.equal(roomState({ state: 'recording', free: 1, dropped: 0 }, rec, 104).text, 'Room for about 7 min.');
});

test('room: storage full in red only when not recording', () => {
  assert.deepEqual(roomState({ state: 'stored', free: 0, dropped: 0 }, LIST, 104), { text: STORAGE_FULL, full: true });
  const rec = { free: 0, recordings: [{ number: 3, state: 'recording', samples: 5, rateHz: 104, seconds: 1, downloaded: false }] };
  assert.deepEqual(roomState({ state: 'recording', free: 0, dropped: 0 }, rec, 104),
    { text: 'No room left after this recording.', full: false });
});

test('room: dropped samples are added', () => {
  assert.equal(roomState({ state: 'stored', free: 60, dropped: 1200 }, { free: 60, recordings: [LIST.recordings[0]] }, 104).text,
    'Room for about 3 h 30 min. 1,200 samples dropped.');
});

test('download is disabled while busy or recording', () => {
  const r = LIST.recordings[0];
  assert.equal(downloadDisabled(r, { busy: false, recording: false }), false);
  assert.equal(downloadDisabled(r, { busy: true, recording: false }), true);
  assert.equal(downloadDisabled(r, { busy: false, recording: true }), true); // the board answers busy
  assert.equal(downloadDisabled({ ...r, samples: 0 }, { busy: false, recording: false }), true);
});
