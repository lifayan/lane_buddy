// The Board tab: connect one or more boards, each shown as a card (board.js), with Start all /
// Stop all for recording them together and one shell that talks to the board picked in it.
import { BoardLink } from './ble.js';
import { BoardSession } from './board.js';
import { ReportsView } from './report-view.js';
import { isStorageFull, startAllPrompt } from './rec-list.js';

const $ = (id) => document.getElementById(id);
const ui = {
  title: $('boards-title'), line: $('boards-line'), connect: $('connect'), pageError: $('page-error'),
  group: $('group'), startAll: $('start-all'), stopAll: $('stop-all'), groupLine: $('group-line'),
  cards: $('cards'), log: $('log'), form: $('cmd-form'), cmd: $('cmd'), target: $('shell-board'),
};

/** @type {BoardSession[]} in the order they were connected */
const sessions = [];
let groupBusy = false;

const rate = () => Number(document.querySelector('input[name=rate]:checked').value);
const connected = () => sessions.filter((s) => s.connected);

/* ---------- log ---------- */

function log(session, text, kind = '') {
  const atBottom = ui.log.scrollHeight - ui.log.scrollTop - ui.log.clientHeight < 24;
  const line = document.createElement('span');
  if (kind) line.className = kind;
  if (session && sessions.length > 1) {
    const who = document.createElement('b');
    who.className = 'who';
    who.textContent = `${session.name} `;
    line.append(who);
  }
  line.append(`${text}\n`);
  ui.log.append(line);
  while (ui.log.childNodes.length > 2000) ui.log.firstChild.remove();
  if (atBottom) ui.log.scrollTop = ui.log.scrollHeight;
}

function showPageError(msg) {
  ui.pageError.textContent = msg;
  ui.pageError.hidden = !msg;
}

/* ---------- page state ---------- */

function renderPage() {
  const on = connected();
  const recording = on.filter((s) => s.recording);
  const n = sessions.length;

  ui.title.textContent = n === 0 ? 'No board connected' : n === 1 ? sessions[0].name : `${n} boards`;
  if (n === 0) {
    ui.line.textContent = 'Turn the XIAO on, then connect. Chrome lists boards named XIAO- or SWIM-.';
  } else if (n === 1) {
    ui.line.textContent = 'Connect another board to record several at once.';
  } else {
    ui.line.textContent = `${on.length} connected` + (recording.length ? `, ${recording.length} recording` : '') + '.';
  }
  ui.connect.textContent = n === 0 ? 'Connect a board' : 'Connect another board';
  ui.connect.classList.toggle('primary', n === 0);

  const tab = $('tab-board');
  tab.classList.toggle('connected', on.length > 0);
  tab.classList.toggle('recording', recording.length > 0);

  // Start all / Stop all only make sense with two or more boards; the rate is shared
  ui.group.hidden = n === 0;
  const many = on.length > 1;
  ui.startAll.hidden = !many;
  ui.stopAll.hidden = !many;
  const idle = on.filter((s) => !s.recording && !s.busy);
  ui.startAll.disabled = groupBusy || idle.length === 0;
  ui.stopAll.disabled = groupBusy || recording.length === 0;
  ui.startAll.lastChild.textContent = idle.length && idle.length < on.length ? `Start the other ${idle.length}` : 'Start all';
  ui.groupLine.textContent = many ? 'Start all sends the start to every board at the same moment.' : '';
  document.querySelectorAll('input[name=rate]').forEach((r) => { r.disabled = recording.length > 0; });
  ui.cards.classList.toggle('many', n > 1);

  renderShellTarget(on);
}

/** The shell's board picker: one option per connected board, keeping the current choice. */
function renderShellTarget(on) {
  const keep = ui.target.value;
  const want = on.map((s) => `${s.id}\n${s.title}`).join('\n\n');
  if (ui.target.dataset.list !== want) {
    ui.target.dataset.list = want;
    ui.target.replaceChildren(...on.map((s) => new Option(s.title, s.id)));
    if (on.some((s) => s.id === keep)) ui.target.value = keep;
  }
  ui.target.closest('.target').hidden = on.length < 2;
  const has = on.length > 0;
  document.querySelectorAll('[data-cmd], #cmd-form button, #cmd').forEach((b) => { b.disabled = !has; });
}

const shellBoard = () => connected().find((s) => s.id === ui.target.value) ?? connected()[0] ?? null;

const host = {
  rate,
  reports: new ReportsView(),
  log,
  changed: renderPage,
  remove(session) {
    session.close();
    sessions.splice(sessions.indexOf(session), 1);
    renderPage();
    drawAll();
  },
};

function drawAll() {
  sessions.forEach((s) => s.drawCharts());
}
window.addEventListener('resize', drawAll);
window.addEventListener('tabshow', (e) => {
  if (e.detail === 'board') drawAll();
});

/* ---------- actions ---------- */

async function connect() {
  showPageError('');
  let link;
  try {
    link = await BoardLink.request();
  } catch (e) {
    if (e.name !== 'NotFoundError') showPageError(e.message); // NotFoundError: picker closed
    return;
  }
  const known = sessions.find((s) => s.id === link.device.id);
  if (known) {
    if (known.connected) showPageError(`${known.name} is already connected.`);
    else known.connect();
    known.card.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
    return;
  }
  const session = new BoardSession(link, host);
  sessions.push(session);
  ui.cards.append(session.card);
  session.render();
  renderPage();
  drawAll(); // the cards' chart sizes change with their number
  await session.connect();
}

/** Starts every connected board that is not recording, all at once. Boards whose storage is full
 *  (on older firmware: whose recording was not downloaded) are asked about once, together, naming
 *  the recording each would delete. */
async function startAll() {
  const targets = connected().filter((s) => !s.recording && !s.busy);
  if (!targets.length) return;
  groupBusy = true;
  targets.forEach((s) => { s.busy = true; s.showError(''); s.render(); });
  renderPage();
  const send = (list, force) => Promise.all(list.map((s) => s.sendStart(force).catch((e) => e.message)));
  try {
    let errs = await send(targets, false);
    const full = targets.filter((s, i) => isStorageFull(errs[i]));
    const choices = await Promise.all(full.map((s) => s.forceChoice()));
    // a board whose recording to delete is unknown is not forced: it shows why
    full.forEach((s, k) => { if (choices[k].error) errs[targets.indexOf(s)] = choices[k].error; });
    const held = full.filter((s, k) => !choices[k].error);
    const victims = choices.filter((c) => !c.error).map((c) => c.victim);
    if (held.length) {
      const again = confirm(startAllPrompt(held.map((s, i) => ({ title: s.title, victim: victims[i] }))));
      if (again) {
        const forced = await send(held, true);
        errs = errs.map((e, i) => (held.includes(targets[i]) ? forced[held.indexOf(targets[i])] : e));
      } else {
        held.forEach((s) => s.showError(s.recList ? 'Not started: storage full.' : 'Not started: its last recording was not downloaded.'));
        errs = errs.map((e, i) => (held.includes(targets[i]) ? null : e));
      }
    }
    targets.forEach((s, i) => { if (errs[i]) s.showError(`Could not start: ${errs[i]}.`); });
  } finally {
    groupBusy = false;
    targets.forEach((s) => { s.busy = false; s.render(); });
    renderPage();
  }
}

async function stopAll() {
  groupBusy = true;
  renderPage();
  try {
    await Promise.all(connected().filter((s) => s.recording).map((s) => s.action(() => s.stop())));
  } finally {
    groupBusy = false;
    renderPage();
  }
}

/* ---------- wiring ---------- */

if (!navigator.bluetooth) {
  $('unsupported').hidden = false;
  ui.connect.disabled = true;
}

ui.connect.addEventListener('click', connect);
ui.startAll.addEventListener('click', startAll);
// a card's "Room for about …" follows the rate the next recording will use
document.querySelectorAll('input[name=rate]').forEach((r) => r.addEventListener('change', () => sessions.forEach((s) => s.render())));
ui.stopAll.addEventListener('click', stopAll);
$('clear-log').addEventListener('click', () => { ui.log.textContent = ''; });

const sendToShell = (text) => {
  const s = shellBoard();
  if (!s) return;
  s.link.send(text).catch((e) => s.showError(e.message));
};
document.querySelectorAll('[data-cmd]').forEach((b) => {
  b.addEventListener('click', () => sendToShell(b.dataset.cmd));
});
ui.form.addEventListener('submit', (e) => {
  e.preventDefault();
  const text = ui.cmd.value.trim();
  if (!text) return;
  ui.cmd.value = '';
  sendToShell(text);
});

window.addEventListener('beforeunload', () => sessions.forEach((s) => s.link.disconnect()));
renderPage();
