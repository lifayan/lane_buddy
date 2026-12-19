// The page: connect, record, download, delete, and a plain shell.
import { BoardLink } from './ble.js';
import { parseStatus, parseError, parseLiveLine, parseBattery, decodeSamples, SAMPLE_SIZE } from './protocol.js';
import { LiveStore, LivePanel } from './chart.js';
import { downloadAll } from './download.js';
import { toCsv } from './csv.js';

const FIRMWARE = 'bringup';

const $ = (id) => document.getElementById(id);
const ui = {
  name: $('board-name'), link: $('link-line'), connect: $('connect'),
  start: $('start'), stop: $('stop'), elapsed: $('elapsed'),
  copy: $('copy-line'), download: $('download'), del: $('delete'),
  transfer: $('transfer'), fill: $('rope-fill'), rope: document.querySelector('.rope'),
  transferText: $('transfer-text'), error: $('error'),
  log: $('log'), form: $('cmd-form'), cmd: $('cmd'),
};

let link = null;
let status = null;      // last parsed `rec info`
let busy = false;       // a download or action is running
let pollTimer = 0;
let quietData = 0;      // `rec data` lines hidden from the log during a download
let liveRunning = false; // the `rec live` loop is polling
let batteryTimer = 0;
let batteryBusy = false; // a `test battery` sent by the page is waiting for its reply
const BATTERY_EVERY_MS = 30000;

const live = new LiveStore(10);
const panels = [
  new LivePanel($('accel-chart'), $('accel-legend'), live,
    { offset: 0, unit: 'm/s²', decimals: 2, minSpan: 4, emptyText: 'Start a recording to see live data.' }),
  new LivePanel($('gyro-chart'), $('gyro-legend'), live,
    { offset: 3, unit: 'rad/s', decimals: 2, minSpan: 1, emptyText: 'Start a recording to see live data.' }),
];
let drawQueued = false;
function drawCharts() {
  if (drawQueued) return;
  drawQueued = true;
  requestAnimationFrame(() => {
    drawQueued = false;
    panels.forEach((p) => p.draw());
  });
}
window.addEventListener('resize', drawCharts);
window.addEventListener('tabshow', (e) => {
  if (e.detail === 'board') drawCharts();
});

/* ---------- formatting ---------- */

const clock = (s) => {
  const t = Math.max(0, Math.round(s));
  const ss = String(t % 60).padStart(2, '0');
  if (t < 3600) return `${Math.floor(t / 60)}:${ss}`;
  return `${Math.floor(t / 3600)}:${String(Math.floor(t / 60) % 60).padStart(2, '0')}:${ss}`;
};
const num = (n) => n.toLocaleString('en-US');
/** Bytes as "940 bytes", "176 kB" or "1.2 MB" (1 kB = 1000 bytes). */
function size(bytes) {
  if (bytes < 1000) return `${bytes} bytes`;
  if (bytes < 1e6) return `${(bytes / 1e3).toFixed(bytes < 1e4 ? 1 : 0)} kB`;
  return `${(bytes / 1e6).toFixed(1)} MB`;
}
const rate = () => Number(document.querySelector('input[name=rate]:checked').value);

function durationOf(s) {
  if (s.seconds !== null) return s.seconds;
  return s.rateHz ? s.samples / s.rateHz : 0;
}

/* ---------- log ---------- */

function log(text, kind = '') {
  const atBottom = ui.log.scrollHeight - ui.log.scrollTop - ui.log.clientHeight < 24;
  const line = document.createElement('span');
  if (kind) line.className = kind;
  line.textContent = `${text}\n`;
  ui.log.append(line);
  while (ui.log.childNodes.length > 2000) ui.log.firstChild.remove();
  if (atBottom) ui.log.scrollTop = ui.log.scrollHeight;
}

function onLine(line) {
  if (batteryBusy && (line === '$ test battery' || parseBattery(line))) return; // shown in the header
  if (line.startsWith('rec live ') || line === '$ rec live' || line.startsWith('$ rec live ')) return;
  if (liveRunning && line === 'rec: error, not recording') return; // the loop's last poll
  if (line.startsWith('rec data ')) {
    quietData++;
    return;
  }
  if (line.startsWith('$ ')) {
    if (/^\$ rec (read|info)\b/.test(line) && busy) return; // download traffic
    if (/^\$ rec info$/.test(line) && pollTimer) return;   // the 1 s status poll
    log(line, 'echo');
    return;
  }
  if (/^rec: /.test(line) && pollTimer && parseStatus(line)?.state === 'recording') {
    return; // poll replies update the status line instead
  }
  if (/^rec end /.test(line) && busy) return;
  const kind = /\[PASS\]|passed, 0 failed/.test(line) ? 'pass' : /\[FAIL\]|error/.test(line) ? 'fail' : '';
  log(line, kind);
}

/* ---------- state ---------- */

function showError(msg) {
  ui.error.textContent = msg;
  ui.error.hidden = !msg;
}

function render() {
  const on = link?.connected ?? false;
  const s = status;
  const recording = s?.state === 'recording';
  const hasCopy = s && (s.state === 'stored' || s.state === 'incomplete') && s.samples > 0;

  ui.connect.textContent = on ? 'Disconnect' : 'Connect';
  // the Board tab shows the board's state while Replay is open
  const tab = document.getElementById('tab-board');
  tab.classList.toggle('connected', on);
  tab.classList.toggle('recording', on && recording);
  ui.connect.classList.toggle('primary', !on);
  ui.start.disabled = !on || busy || recording;
  ui.stop.disabled = !on || busy || !recording;
  ui.download.disabled = !on || busy || !hasCopy;
  ui.del.disabled = !on || busy || recording || !s || s.state === 'idle';
  document.querySelectorAll('input[name=rate]').forEach((r) => { r.disabled = !on || recording; });
  document.querySelectorAll('[data-cmd], #cmd-form button, #cmd').forEach((b) => { b.disabled = !on; });

  if (!on) {
    ui.copy.textContent = 'Not connected.';
    ui.elapsed.textContent = '';
    ui.elapsed.classList.remove('on');
    return;
  }
  if (!s) {
    ui.copy.textContent = 'Asking the board…';
    return;
  }
  if (recording) {
    const max = s.maxSamples ? s.maxSamples / (s.samples > 0 && s.seconds ? s.samples / s.seconds : rate()) : null;
    ui.elapsed.classList.add('on');
    ui.elapsed.innerHTML = '';
    ui.elapsed.append(`${clock(s.seconds ?? 0)} recorded `);
    const small = document.createElement('small');
    small.textContent = max ? `(${clock(max)} max)` : '';
    ui.elapsed.append(small);
  } else {
    ui.elapsed.classList.remove('on');
    ui.elapsed.textContent = '';
  }

  let text;
  switch (s.state) {
    case 'idle':
      text = 'Nothing recorded.';
      break;
    case 'recording':
      text = `Recording, ${num(s.samples)} samples so far (${size(s.samples * SAMPLE_SIZE)}).`;
      break;
    case 'stored':
      text = `${num(s.samples)} samples at ${s.rateHz} Hz, ${s.seconds.toFixed(1)} s, ` +
        `${size(s.samples * SAMPLE_SIZE)} to download. ` +
        (s.downloaded ? 'Downloaded.' : 'Not downloaded yet.');
      break;
    case 'incomplete':
      text = `${num(s.samples)} samples at ${s.rateHz} Hz, ${size(s.samples * SAMPLE_SIZE)} to download. ` +
        'Cut off by a reset, but it can still be downloaded.';
      break;
  }
  if (s.dropped) text += ` ${num(s.dropped)} samples dropped.`;
  ui.copy.textContent = text;
}

function setLink(s) {
  if (!link?.connected) {
    ui.name.textContent = 'No board connected';
    ui.link.textContent = 'Turn the XIAO on, then connect. Chrome lists boards named XIAO- or SWIM-.';
    ui.link.classList.remove('live');
    return;
  }
  ui.name.textContent = link.name;
  ui.link.textContent = s?.link ? `Connected over ${s.link}` : 'Connected';
  ui.link.classList.add('live');
}

/** Sends `rec info`, updates the page, and resolves to the status (null if unreadable). */
async function refresh() {
  const lines = await link.command('rec info');
  const s = lines.map(parseStatus).find(Boolean) ?? null;
  const err = lines.map(parseError).find((e) => e !== null);
  if (err) showError(`The board says: ${err}.`);
  if (s) {
    status = s;
    if (s.link) setLink(s);
  }
  syncPoll();
  render();
  return s;
}

/* While recording, ask for the status every second. */
function syncPoll() {
  const want = status?.state === 'recording' && link?.connected;
  if (want && !liveRunning) liveLoop();
  if (want && !pollTimer) {
    pollTimer = setInterval(() => {
      if (!busy) refresh().catch(() => {});
    }, 1000);
  } else if (!want && pollTimer) {
    clearInterval(pollTimer);
    pollTimer = 0;
  }
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/* ---------- battery ---------- */

/* A single-cell LiPo: roughly empty at 3.3 V and full at 4.2 V (a rough guide, not a fuel gauge;
 * with USB in, the reading is the charger's voltage). */
const percentOf = (v) => Math.max(0, Math.min(100, Math.round(((v - 3.3) / (4.2 - 3.3)) * 100)));

function showBattery(b) {
  const el = $('battery');
  const text = $('battery-text');
  el.hidden = false;
  text.textContent = '';
  if (b.volts === null) {
    text.textContent = b.note === 'not on this board' ? 'No battery reading on this board' : `Battery: ${b.note}`;
    $('battery-fill').style.width = '0';
    el.classList.toggle('low', b.note !== 'not on this board');
    return;
  }
  const pct = percentOf(b.volts);
  $('battery-fill').style.width = `${pct}%`;
  el.classList.toggle('low', !b.ok);
  text.append(`Battery ${b.volts.toFixed(2)} V `);
  const small = document.createElement('small');
  small.textContent = b.note ? `(${b.note})` : `(about ${pct}%)`;
  text.append(small);
}

async function readBattery() {
  if (!link?.connected || busy || batteryBusy) return;
  batteryBusy = true;
  try {
    const lines = await link.command('test battery', (l) => parseBattery(l) !== null, 3000);
    const b = lines.map(parseBattery).find(Boolean);
    if (b) showBattery(b);
  } catch {
    // a slow reply or a lost link: the next reading tries again
  } finally {
    batteryBusy = false;
  }
}

function startBattery() {
  clearInterval(batteryTimer);
  readBattery();
  batteryTimer = setInterval(readBattery, BATTERY_EVERY_MS);
}

const isLiveDone = (line) => /rec live \d+ /.test(line) || parseError(line) !== null;

/* While recording, ask for the newest samples back to back (each reply carries what arrived
 * since the last one) and feed the charts. Ends when the recording or the link does. */
async function liveLoop() {
  liveRunning = true;
  live.reset(status?.samples > 0 && status.seconds > 0 ? status.samples / status.seconds : rate());
  drawCharts();
  let next = 0; // 0 on a reconnect: the board answers with its newest samples
  try {
    while (link?.connected && status?.state === 'recording') {
      const lines = await link.command(`rec live ${next}`, isLiveDone, 3000);
      if (lines.some((l) => parseError(l) !== null)) break;
      let got = 0;
      for (const l of lines) {
        const r = parseLiveLine(l);
        if (r) {
          live.push(r.first, r.samples);
          next = r.first + r.count;
          got = r.count;
        }
      }
      drawCharts();
      await sleep(got > 0 ? 40 : 100);
    }
  } catch {
    // link lost or a bad line: the status poll or the disconnect handler takes over
  } finally {
    liveRunning = false;
  }
}

/** Runs one user action with the buttons locked; shows its error. */
async function action(fn) {
  busy = true;
  showError('');
  render();
  try {
    await fn();
  } catch (e) {
    showError(e.message);
  } finally {
    busy = false;
    render();
  }
}

/* ---------- actions ---------- */

async function connect() {
  if (link?.connected) {
    link.disconnect();
    return;
  }
  showError('');
  let l;
  try {
    l = await BoardLink.request();
  } catch (e) {
    if (e.name !== 'NotFoundError') showError(e.message); // NotFoundError: picker closed
    return;
  }
  ui.connect.disabled = true;
  ui.name.textContent = l.name;
  ui.link.textContent = 'Connecting…';
  try {
    await l.connect();
  } catch (e) {
    ui.connect.disabled = false;
    setLink(null);
    showError(`Could not connect to ${l.name}: ${e.message}`);
    return;
  }
  link = l;
  link.onLine(onLine);
  link.onDisconnect(() => {
    clearInterval(batteryTimer);
    $('battery').hidden = true;
    log(`${l.name} disconnected`, 'note');
    status = null;
    syncPoll();
    setLink(null);
    render();
  });
  ui.connect.disabled = false;
  log(`connected to ${l.name}`, 'note');
  setLink({});
  render();
  try {
    await refresh();
  } catch (e) {
    showError(e.message);
  }
  startBattery();
}

async function start() {
  const reply = async (force) => {
    const lines = await link.command(`rec start ${rate()}${force ? ' force' : ''}`);
    return lines.map(parseError).find((e) => e !== null) ?? null;
  };
  let err = await reply(false);
  if (err && /not downloaded/.test(err)) {
    if (!confirm('The recording on the board has not been downloaded. Record over it?')) return;
    err = await reply(true);
  }
  if (err && /already recording/.test(err)) {
    await refresh(); // the page was behind the board: show the recording that is running
    return;
  }
  if (err) throw new Error(`Could not start: ${err}.`);
  await refresh();
}

async function stop() {
  const lines = await link.command('rec stop');
  const err = lines.map(parseError).find((e) => e !== null);
  if (err) throw new Error(`Could not stop: ${err}.`);
  await refresh();
}

async function del() {
  if (status && !status.downloaded && status.state !== 'idle' &&
      !confirm('This recording has not been downloaded. Delete it from the board anyway?')) {
    return;
  }
  const lines = await link.command('rec erase');
  const err = lines.map(parseError).find((e) => e !== null);
  if (err) throw new Error(`Could not delete: ${err}.`);
  await refresh();
}

function setProgress(f, text) {
  ui.fill.style.width = `${(f * 100).toFixed(1)}%`;
  ui.rope.setAttribute('aria-valuenow', String(Math.round(f * 100)));
  ui.transferText.textContent = text;
}

async function download() {
  const s = await refresh();
  if (!s || !(s.state === 'stored' || s.state === 'incomplete') || s.samples === 0) {
    throw new Error('There is no recording on the board to download.');
  }
  const total = s.samples * SAMPLE_SIZE;
  const t0 = performance.now();
  quietData = 0;
  ui.transfer.hidden = false;
  setProgress(0, `Downloading ${size(total)}…`);
  let bytes;
  try {
    bytes = await downloadAll(link, total, (f) => {
      const secs = (performance.now() - t0) / 1000;
      const left = f > 0 ? secs / f - secs : 0;
      setProgress(f, `${Math.round(f * 100)}%, ${size(Math.round(f * total))} of ${size(total)}, ${clock(left)} left`);
    });
  } catch (e) {
    setProgress(0, '');
    ui.transfer.hidden = true;
    throw new Error(`${e.message}. Nothing was saved; the recording is still on the board.`);
  }
  const secs = (performance.now() - t0) / 1000;
  const meta = { board: link.name, rateHz: s.rateHz, samples: s.samples, durationS: durationOf(s), firmware: FIRMWARE };
  const csv = toCsv(meta, decodeSamples(bytes));
  const stamp = new Date().toISOString().replace(/\..*$/, '').replace(/:/g, '-');
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([csv], { type: 'text/csv' }));
  a.download = `${link.name}_${stamp}.csv`;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
  setProgress(1, `Downloaded ${size(total)} in ${secs.toFixed(1)} s (${size(Math.round(total / secs))}/s). ` +
    `Saved ${a.download}, ${size(csv.length)}, ${num(s.samples)} samples.`);
  log(`downloaded ${num(total)} bytes in ${quietData} checked lines`, 'note');
  await refresh();
}

/* ---------- wiring ---------- */

if (!navigator.bluetooth) {
  $('unsupported').hidden = false;
  ui.connect.disabled = true;
}

ui.connect.addEventListener('click', connect);
ui.start.addEventListener('click', () => action(start));
ui.stop.addEventListener('click', () => action(stop));
ui.del.addEventListener('click', () => action(del));
ui.download.addEventListener('click', () => action(download));
$('battery-check').addEventListener('click', readBattery);
$('clear-log').addEventListener('click', () => { ui.log.textContent = ''; });

document.querySelectorAll('[data-cmd]').forEach((b) => {
  b.addEventListener('click', () => link?.send(b.dataset.cmd).catch((e) => showError(e.message)));
});

ui.form.addEventListener('submit', (e) => {
  e.preventDefault();
  const text = ui.cmd.value.trim();
  if (!text || !link?.connected) return;
  ui.cmd.value = '';
  link.send(text).catch((err) => showError(err.message));
});

window.addEventListener('beforeunload', () => link?.disconnect());
render();
