// One connected board: its link, recording status, live charts, battery, its recordings (a list
// with Download CSV and Delete on each, or one recording on older firmware) and swim report, shown
// as a card built from <template id="board-card">; its saved reports are on the Reports tab. The
// page (app.js) holds one BoardSession per board.
import { BoardLink } from './ble.js';
import { parseStatus, parseError, parseLiveLine, parseBattery, parseTempLine, parseLabel, parseLabelError, labelCommand, firmwareText, decodeSamples, parseRecListLine, SAMPLE_SIZE } from './protocol.js';
import { LiveStore, LivePanel } from './chart.js';
import { downloadAll } from './download.js';
import { toCsv, fileName } from './csv.js';
import { readSwimReport, swimPool, swimRest, reportSummary as reportLine, fillReportTable } from './swim.js';
import { reportSummary } from './report-summary.js';
import { summaryHtml } from './report-view.js';
import { SavedReports, setClock, readTemp, liveTempText } from './reports.js';
import { downloadReport } from './report-csv.js';
import { readRecList, isStorageFull, forcePrompt, deletePrompt, recordingText, clock, showsOldButtons, forceChoice, roomState, downloadDisabled } from './rec-list.js';

const FIRMWARE = 'bringup';
const BATTERY_EVERY_MS = 30000;
const TEMP_EVERY_MS = 5000;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const isLiveDone = (line) => /rec live \d+ /.test(line) || parseError(line) !== null;
const isVersionDone = (line) => firmwareText(line) !== null;
const LABEL_FAILED = 'Could not set the label';
const isUnknownLabel = (line) => line === 'label: command not found'; // firmware without it
const isLabelDone = (line) => parseLabel(line) !== null || parseLabelError(line) !== null || isUnknownLabel(line);

/* ---------- formatting ---------- */

export { clock };
const num = (n) => n.toLocaleString('en-US');
/** Bytes as "940 bytes", "176 kB" or "1.2 MB" (1 kB = 1000 bytes). */
function size(bytes) {
  if (bytes < 1000) return `${bytes} bytes`;
  if (bytes < 1e6) return `${(bytes / 1e3).toFixed(bytes < 1e4 ? 1 : 0)} kB`;
  return `${(bytes / 1e6).toFixed(1)} MB`;
}
function durationOf(s) {
  if (s.seconds !== null) return s.seconds;
  return s.rateHz ? s.samples / s.rateHz : 0;
}
/* A single-cell LiPo: roughly empty at 3.3 V and full at 4.2 V (a rough guide, not a fuel gauge;
 * with USB in, the reading is the charger's voltage, battery or not). */
const percentOf = (v) => Math.max(0, Math.min(100, Math.round(((v - 3.3) / (4.2 - 3.3)) * 100)));

/** Where this browser kept a board's label before the board did; still used for firmware without
 *  the `label` command. */
const labelKey = (name) => `board-label:${name}`;

export class BoardSession {
  /** link: a BoardLink that is not connected yet. host: {rate(), log(text, kind), changed(),
   *  reports} with reports the Reports tab (a ReportsView). */
  constructor(link, host) {
    this.link = link;
    this.host = host;
    this.status = null;     // last parsed `rec info`
    this.recList = undefined; // {recordings (newest first), free} from `rec list`; null on older
                              // firmware (one recording); undefined until asked
    this.listBusy = false;  // the page's own `rec list` is running: its lines stay out of the log
    this.listKey = '';      // the rows on the card, to rebuild them only when the list changes
    this.busy = false;      // a download or action is running
    this.pollTimer = 0;
    this.quietData = 0;     // `rec data` lines hidden from the log during a download
    this.liveRunning = false;
    this.batteryTimer = 0;
    this.batteryBusy = false;
    this.tempTimer = 0;
    this.tempBusy = false;
    this.connecting = false;
    this.linkText = '';
    this.swimBusy = false;  // a swim report is being collected
    this.report = null;     // the last complete swim report
    this.boardPool = null;  // the pool length the board last gave, in metres
    this.boardRest = null;  // the rest threshold the board last gave, in seconds
    this.boardLabel = null; // the label the board last gave ('' for none), null until it has
    this.labelTyped = false; // the box holds text not yet sent
    this.buildCard();
    link.onLine((line) => this.onLine(line));
    link.onDisconnect(() => this.onDisconnect());
  }

  get name() {
    return this.link.name;
  }

  get id() {
    return this.link.device.id;
  }

  get connected() {
    return this.link.connected;
  }

  get recording() {
    return this.connected && this.status?.state === 'recording';
  }

  /** The board's label (a body position or a swimmer). */
  get label() {
    return this.boardLabel ?? localStorage.getItem(labelKey(this.name)) ?? '';
  }

  /** The board's name with its label, for the log and messages: "XIAO-F89D (left wrist)". */
  get title() {
    return this.label ? `${this.name} (${this.label})` : this.name;
  }

  /* ---------- card ---------- */

  buildCard() {
    const card = document.getElementById('board-card').content.firstElementChild.cloneNode(true);
    const q = (sel) => card.querySelector(sel);
    this.card = card;
    this.ui = {
      name: q('.card-name'), label: q('.card-label'), link: q('.card-link'), firmware: q('.card-firmware'),
      connect: q('.card-connect'), remove: q('.card-remove'), off: q('.card-off'),
      battery: q('.battery'), batteryFill: q('.battery-fill'), batteryText: q('.battery-text'),
      batteryCheck: q('.battery-check'),
      start: q('.start'), stop: q('.stop'), elapsed: q('.elapsed'),
      copy: q('.copy'), actions: q('.copy-row .actions'), download: q('.download'), del: q('.delete'),
      list: q('.rec-list'),
      transfer: q('.transfer'), fill: q('.rope-fill'), rope: q('.rope'), transferText: q('.transfer-text'),
      error: q('.error'),
      pool: q('.pool'), rest: q('.rest'), position: q('.position'), refresh: q('.refresh'), reportNote: q('.report-note'),
      reportBlock: q('.report-block'), reportSummary: q('.report-summary'), reportCsv: q('.report-csv'),
      reportError: q('.report-error'), reportStorage: q('.report-storage'), reportScroll: q('.report-scroll'),
      reportHead: q('.report-table thead tr'), reportBody: q('.report-table tbody'),
      temps: q('.temps'),
    };
    this.saved = new SavedReports({
      shell: this.link,
      connected: () => this.connected,
      recording: () => this.recording,
      title: () => this.title,
      name: this.name,
      label: () => this.label,
      changed: () => {
        this.showStorage();
        this.host.reports.render();
      },
    }, this.id);
    this.host.reports.add(this.saved);
    this.ui.name.textContent = this.name;
    this.showLabel();
    this.ui.label.addEventListener('input', () => (this.labelTyped = true));
    this.ui.label.addEventListener('change', () => this.saveLabel()); // on Enter or leaving the box
    q('.accel-chart').setAttribute('aria-label', `${this.name}: acceleration x, y and z over the last 10 seconds`);
    q('.gyro-chart').setAttribute('aria-label', `${this.name}: rotation rate x, y and z over the last 10 seconds`);

    this.live = new LiveStore(10);
    const empty = 'Start a recording to see live data.';
    this.panels = [
      new LivePanel(q('.accel-chart'), q('.accel-legend'), this.live,
        { offset: 0, unit: 'm/s²', decimals: 2, minSpan: 4, emptyText: empty }),
      new LivePanel(q('.gyro-chart'), q('.gyro-legend'), this.live,
        { offset: 3, unit: 'rad/s', decimals: 2, minSpan: 1, emptyText: empty }),
    ];
    this.drawQueued = false;

    this.ui.connect.addEventListener('click', () => (this.connected ? this.link.disconnect() : this.connect()));
    this.ui.remove.addEventListener('click', () => this.host.remove(this));
    this.ui.off.addEventListener('click', () => this.powerOff());
    this.ui.start.addEventListener('click', () => this.action(() => this.start()));
    this.ui.stop.addEventListener('click', () => this.action(() => this.stop()));
    this.ui.del.addEventListener('click', () => this.action(() => this.del()));
    this.ui.download.addEventListener('click', () => this.action(() => this.download()));
    this.ui.batteryCheck.addEventListener('click', () => this.readBattery());
    this.ui.pool.addEventListener('change', () => this.setPool());
    this.ui.rest.addEventListener('change', () => this.setRest());
    this.ui.refresh.addEventListener('click', () => this.readReport());
    this.ui.reportCsv.addEventListener('click', () => downloadReport(this.name, this.label, { report: this.report }));
  }

  drawCharts() {
    if (this.drawQueued) return;
    this.drawQueued = true;
    requestAnimationFrame(() => {
      this.drawQueued = false;
      this.panels.forEach((p) => p.draw());
    });
  }

  showError(msg) {
    this.ui.error.textContent = msg;
    this.ui.error.hidden = !msg;
  }

  log(text, kind) {
    this.host.log(this, text, kind);
  }

  render() {
    const { ui } = this;
    const on = this.connected;
    const s = this.status;
    const recording = s?.state === 'recording';
    const hasCopy = s && !s.damaged && (s.state === 'stored' || s.state === 'incomplete') && s.samples > 0;

    this.card.classList.toggle('offline', !on);
    this.card.classList.toggle('is-recording', on && recording);
    ui.connect.textContent = on ? 'Disconnect' : this.connecting ? 'Connecting…' : 'Reconnect';
    ui.connect.disabled = this.connecting;
    ui.connect.classList.toggle('primary', !on && !this.connecting);
    ui.remove.hidden = on || this.connecting;
    ui.off.hidden = !on;
    ui.label.disabled = !on; // the label is written to the board
    ui.off.disabled = this.busy;
    ui.start.disabled = !on || this.busy || recording;
    ui.stop.disabled = !on || this.busy || !recording;
    ui.download.disabled = !on || this.busy || !hasCopy;
    ui.del.disabled = !on || this.busy || recording || !s || s.state === 'idle';
    ui.actions.hidden = !showsOldButtons(this.recList); // the one-recording buttons
    this.renderList();
    ui.pool.disabled = !on || this.swimBusy;
    ui.rest.disabled = !on || this.swimBusy;
    ui.refresh.disabled = !on || this.swimBusy;
    this.saved.render();

    if (this.connecting) ui.link.textContent = 'Connecting…';
    else if (!on) ui.link.textContent = 'Disconnected. Turn the board on and press Reconnect.';
    else ui.link.textContent = this.linkText ? `Connected over ${this.linkText}` : 'Connected';
    ui.link.classList.toggle('live', on);
    if (!on) ui.battery.hidden = true;

    if (!on || !s) {
      ui.copy.textContent = on ? 'Asking the board…' : 'Not connected.';
      ui.elapsed.textContent = '';
      ui.elapsed.classList.remove('on');
      return;
    }
    if (recording) {
      const perS = s.samples > 0 && s.seconds ? s.samples / s.seconds : this.host.rate();
      const max = s.maxSamples ? s.maxSamples / perS : null;
      ui.elapsed.classList.add('on');
      ui.elapsed.textContent = `${clock(s.seconds ?? 0)} recorded `;
      const small = document.createElement('small');
      small.textContent = max ? `(${clock(max)} max)` : '';
      ui.elapsed.append(small);
    } else {
      ui.elapsed.classList.remove('on');
      ui.elapsed.textContent = '';
    }

    if (this.recList) {
      this.renderRoom();
      return;
    }
    ui.copy.classList.remove('full');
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
        text = s.damaged ? 'Recording damaged — erase needed.'
          : `${num(s.samples)} samples at ${s.rateHz} Hz, ${size(s.samples * SAMPLE_SIZE)} to download. ` +
            'Cut off by a reset, but it can still be downloaded.';
        break;
    }
    if (s.dropped) text += ` ${num(s.dropped)} samples dropped.`;
    ui.copy.textContent = text;
  }

  /** The rows of `rec list`, newest first, each with Download CSV and Delete. Rebuilt only when
   *  the list changes, so a button keeps its focus through the 1 s status poll. */
  renderList() {
    const { ui } = this;
    const list = this.connected ? this.recList : null;
    ui.list.hidden = !list || list.recordings.length === 0;
    if (!list) return;
    const key = JSON.stringify(list.recordings.map((r) => [r.number, r.state, r.samples, r.downloaded]));
    if (key !== this.listKey) {
      this.listKey = key;
      ui.list.replaceChildren(...list.recordings.map((r) => this.recordingRow(r)));
    }
    const live = this.status?.state === 'recording' ? this.status.seconds : null;
    const recording = this.status?.state === 'recording';
    list.recordings.forEach((r, i) => {
      const row = ui.list.children[i];
      row.querySelector('.rec-detail').textContent = recordingText(r, live).detail;
      const download = row.querySelector('.rec-download');
      const del = row.querySelector('.rec-delete');
      // the board answers `rec read` with busy while recording
      if (download) {
        download.disabled = downloadDisabled(r, { busy: this.busy, recording });
        download.title = recording ? 'Stop the recording to download' : '';
      }
      if (del) del.disabled = this.busy;
    });
  }

  recordingRow(r) {
    const li = document.createElement('li');
    li.className = 'rec-row';
    li.classList.toggle('is-live', r.state === 'recording');
    li.classList.toggle('is-new', r.state !== 'recording' && !r.downloaded);
    const text = recordingText(r);
    const name = document.createElement('span');
    name.className = 'rec-name';
    name.textContent = text.name;
    const detail = document.createElement('span');
    detail.className = 'rec-detail';
    detail.textContent = text.detail;
    li.append(name, detail);
    if (r.state === 'recording') return li;
    const actions = document.createElement('span');
    actions.className = 'rec-actions';
    if (r.samples > 0) {
      const download = document.createElement('button');
      download.className = 'primary rec-download';
      download.textContent = 'Download CSV';
      download.setAttribute('aria-label', `Download recording ${r.number} as CSV`);
      download.addEventListener('click', () => this.action(() => this.downloadRecording(r.number)));
      actions.append(download);
    }
    const del = document.createElement('button');
    del.className = 'danger rec-delete';
    del.textContent = 'Delete';
    del.setAttribute('aria-label', `Delete recording ${r.number}`);
    del.addEventListener('click', () => this.action(() => this.deleteRecording(r.number)));
    actions.append(del);
    li.append(actions);
    return li;
  }

  /** Under the list: the room left (from the status poll's free count when it has one), or
   *  that storage is full. */
  renderRoom() {
    const { text, full } = roomState(this.status, this.recList, this.host.rate());
    this.ui.copy.textContent = text;
    this.ui.copy.classList.toggle('full', full);
  }

  /** render(), then tell the page (tab dot, Start all / Stop all). */
  update() {
    this.render();
    this.host.changed();
  }

  /* ---------- link ---------- */

  async connect() {
    this.connecting = true;
    this.showError('');
    this.update();
    try {
      await this.link.connect();
    } catch (e) {
      this.showError(`Could not connect to ${this.name}: ${e.message}`);
      return false;
    } finally {
      this.connecting = false;
      this.update();
    }
    this.log(`connected to ${this.title}`, 'note');
    try {
      await setClock(this.link); // first, so a recording started now has its time
    } catch (e) {
      this.log(`could not set the board's clock: ${e.message}`, 'note');
    }
    try {
      await this.refresh();
      await this.readList();
    } catch (e) {
      this.showError(e.message);
    }
    this.startBattery();
    this.readLabel();
    this.readVersion();
    this.readPool();
    this.readRest();
    this.saved.load();
    return true;
  }

  onDisconnect() {
    clearInterval(this.batteryTimer);
    this.log(`${this.title} disconnected`, 'note');
    this.status = null;
    this.recList = undefined; // the next connect may find other firmware
    this.linkText = '';
    this.ui.firmware.hidden = true;
    this.syncPoll();
    this.update();
  }

  /** Disconnects and stops every timer; the page removes the card. */
  close() {
    clearInterval(this.batteryTimer);
    clearInterval(this.pollTimer);
    this.pollTimer = 0;
    clearInterval(this.tempTimer);
    this.saved.close();
    this.host.reports.remove(this.saved);
    this.link.disconnect();
    this.card.remove();
  }

  onLine(line) {
    const recompute = this.swimBusy && /^swim: recomputing (\d+) samples$/.exec(line);
    if (recompute) {
      this.ui.reportNote.textContent =
        `The board is working through ${num(Number(recompute[1]))} recorded samples. This can take a while.`;
    }
    if (this.batteryBusy && (line === '$ test battery' || parseBattery(line))) return; // shown on the card
    if (this.tempBusy && (line === '$ temp' || parseTempLine(line))) return; // shown on the card
    if (line.startsWith('rec live ') || line === '$ rec live' || line.startsWith('$ rec live ')) return;
    if (this.liveRunning && line === 'rec: error, not recording') return; // the loop's last poll
    if (line.startsWith('rec data ')) {
      this.quietData++;
      return;
    }
    if (this.listBusy && (line === '$ rec list' || parseRecListLine(line))) return; // shown as the list
    if (line.startsWith('$ ')) {
      if (/^\$ rec (read|info)\b/.test(line) && this.busy) return; // download traffic
      if (/^\$ rec info$/.test(line) && this.pollTimer) return;   // the 1 s status poll
      this.log(line, 'echo');
      return;
    }
    if (/^rec: /.test(line) && this.pollTimer && parseStatus(line)?.state === 'recording') {
      return; // poll replies update the card instead
    }
    if (/^rec end /.test(line) && this.busy) return;
    const kind = /\[PASS\]|passed, 0 failed/.test(line) ? 'pass' : /\[FAIL\]|error/.test(line) ? 'fail' : '';
    this.log(line, kind);
  }

  /** Sends `rec info`, updates the card, and resolves to the status (null if unreadable). */
  async refresh() {
    const lines = await this.link.command('rec info');
    const s = lines.map(parseStatus).find(Boolean) ?? null;
    const err = lines.map(parseError).find((e) => e !== null);
    if (err) this.showError(`The board says: ${err}.`);
    const before = this.status?.state;
    if (s) {
      this.status = s;
      if (s.link) this.linkText = s.link;
    }
    this.syncPoll();
    this.update();
    // a recording began or ended (also by itself: storage full, or the board lay still): the
    // board's saved reports and its list of recordings changed with it
    if (s && before && (before === 'recording') !== (s.state === 'recording')) {
      this.saved.load();
      await this.readList();
    }
    return s;
  }

  /** Reads `rec list` into the card; resolves to true when the card's list is now current
   *  (also on older firmware, which has none: recList null). A failure keeps the list the card
   *  has, says why, and resolves to false. */
  async readList() {
    if (this.recList === null) return true;
    if (!this.connected) return false;
    this.listBusy = true;
    let ok = false;
    try {
      this.recList = await readRecList(this.link);
      ok = true;
    } catch (e) {
      this.showError(`Could not read the list of recordings: ${e.message}.`);
    } finally {
      this.listBusy = false;
    }
    this.update();
    return ok;
  }

  /* While recording, ask for the status every second and run the live loop. */
  syncPoll() {
    const want = this.recording;
    if (want && !this.liveRunning) this.liveLoop();
    if (want && !this.pollTimer) {
      this.pollTimer = setInterval(() => {
        if (!this.busy) this.refresh().catch(() => {});
      }, 1000);
    } else if (!want && this.pollTimer) {
      clearInterval(this.pollTimer);
      this.pollTimer = 0;
    }
    this.syncTemp();
  }

  /* The temperature, shown while connected. */
  syncTemp() {
    if (this.connected && !this.tempTimer) {
      this.tempTimer = setInterval(() => this.readTemp(), TEMP_EVERY_MS);
      this.readTemp();
    } else if (!this.connected) {
      clearInterval(this.tempTimer);
      this.tempTimer = 0;
      this.ui.temps.hidden = true;
    }
  }

  async readTemp() {
    if (!this.connected || this.tempBusy) return;
    this.tempBusy = true;
    try {
      const t = await readTemp(this.link);
      if (t && this.connected) {
        this.ui.temps.textContent = liveTempText(t);
        this.ui.temps.hidden = false;
      }
    } catch {
      // a slow reply or a lost link: the next reading tries again
    } finally {
      this.tempBusy = false;
    }
  }

  /* Ask for the newest samples back to back (each reply carries what arrived since the last
   * one) and feed the charts. Ends when the recording or the link does. */
  async liveLoop() {
    this.liveRunning = true;
    const s = this.status;
    this.live.reset(s?.samples > 0 && s.seconds > 0 ? s.samples / s.seconds : this.host.rate());
    this.drawCharts();
    let next = 0; // 0 on a reconnect: the board answers with its newest samples
    try {
      while (this.recording) {
        const lines = await this.link.command(`rec live ${next}`, isLiveDone, 3000);
        if (lines.some((l) => parseError(l) !== null)) break;
        let got = 0;
        for (const l of lines) {
          const r = parseLiveLine(l);
          if (r) {
            this.live.push(r.first, r.samples);
            next = r.first + r.count;
            got = r.count;
          }
        }
        this.drawCharts();
        await sleep(got > 0 ? 40 : 100);
      }
    } catch {
      // link lost or a bad line: the status poll or the disconnect handler takes over
    } finally {
      this.liveRunning = false;
    }
  }

  /* ---------- label ---------- */

  showLabel() {
    if (!this.labelTyped) this.ui.label.value = this.label;
  }

  /** Sends a `label` command; resolves to the label the board answers with ('' for none), or
   *  null for firmware without the command. Throws with the board's reason. */
  async sendLabel(command) {
    const lines = await this.link.command(command, isLabelDone, 3000);
    const err = lines.map(parseLabelError).find((e) => e !== null);
    if (err !== undefined) throw new Error(err);
    const reply = lines.map(parseLabel).find(Boolean);
    return reply ? reply.label ?? '' : null;
  }

  /** Takes the board's label as this card's, and forgets the browser's own copy. */
  adoptLabel(label) {
    this.boardLabel = label;
    localStorage.removeItem(labelKey(this.name));
    this.showLabel();
    this.update();
  }

  /** Asks for the board's firmware version and shows it in the card's details. */
  async readVersion() {
    try {
      const lines = await this.link.command('version', isVersionDone);
      const text = lines.map(firmwareText).find(Boolean);
      if (!text || !this.connected) return;
      this.ui.firmware.textContent = text;
      this.ui.firmware.hidden = false;
    } catch {
      // a slow reply or a lost link: the card shows no version
    }
  }

  /** Reads the board's label. A board without one gets the label this browser holds, once. */
  async readLabel() {
    let label;
    try {
      label = await this.sendLabel('label');
    } catch {
      return; // a slow reply or a lost link: the card keeps what it has
    }
    if (label === null) return;
    const local = localStorage.getItem(labelKey(this.name));
    if (label === '' && local) {
      await this.writeLabel(local);
    } else {
      this.adoptLabel(label);
    }
  }

  /** Writes a label to the board ('' clears it); on failure the card says why. */
  async writeLabel(text) {
    const command = labelCommand(text);
    try {
      if (command === null) throw new Error('too long');
      const label = await this.sendLabel(command);
      if (label !== null) {
        this.adoptLabel(label);
      } else { // firmware without the command: this browser keeps it, as before
        if (text.trim()) localStorage.setItem(labelKey(this.name), text.trim());
        else localStorage.removeItem(labelKey(this.name));
        this.showLabel();
        this.update();
      }
      if (this.ui.error.textContent.startsWith(LABEL_FAILED)) this.showError('');
    } catch (e) {
      this.showError(`${LABEL_FAILED}: ${e.message}.`);
    }
  }

  async saveLabel() {
    const text = this.ui.label.value;
    await this.writeLabel(text); // labelTyped keeps the text in the box until the board answers
    if (this.ui.label.value === text) {
      this.labelTyped = false;
      this.showLabel();
    }
  }

  /* ---------- battery ---------- */

  showBattery(b) {
    const { ui } = this;
    ui.battery.hidden = false;
    ui.batteryText.textContent = '';
    if (b.volts === null) {
      ui.batteryText.textContent = b.note === 'not on this board' ? 'No battery reading on this board' : `Battery: ${b.note}`;
      ui.batteryFill.style.width = '0';
      ui.battery.classList.toggle('low', b.note !== 'not on this board');
      return;
    }
    const pct = percentOf(b.volts);
    ui.batteryFill.style.width = `${pct}%`;
    ui.battery.classList.toggle('low', !b.ok);
    ui.batteryText.append(`Battery ${b.volts.toFixed(2)} V `);
    const small = document.createElement('small');
    small.textContent = b.note ? `(${b.note})` : `(about ${pct}%)`;
    ui.batteryText.append(small);
  }

  async readBattery() {
    if (!this.connected || this.busy || this.batteryBusy) return;
    this.batteryBusy = true;
    try {
      const lines = await this.link.command('test battery', (l) => parseBattery(l) !== null, 3000);
      const b = lines.map(parseBattery).find(Boolean);
      if (b) this.showBattery(b);
    } catch {
      // a slow reply or a lost link: the next reading tries again
    } finally {
      this.batteryBusy = false;
    }
  }

  startBattery() {
    clearInterval(this.batteryTimer);
    this.readBattery();
    this.batteryTimer = setInterval(() => this.readBattery(), BATTERY_EVERY_MS);
  }

  /* ---------- swim report ---------- */

  showReportError(msg) {
    this.ui.reportError.textContent = msg;
    this.ui.reportError.hidden = !msg;
  }

  /** Puts the board's pool length in the field, unless someone is typing there. */
  showPool(metres) {
    this.boardPool = metres;
    if (document.activeElement !== this.ui.pool) this.ui.pool.value = metres ?? '';
  }

  async readPool() {
    try {
      this.showPool(await swimPool(this.link));
    } catch {
      // firmware without the swim commands, or a lost link: Refresh says which
    }
  }

  async setPool() {
    this.showReportError('');
    this.ui.reportNote.textContent = '';
    try {
      const metres = await swimPool(this.link, this.ui.pool.value);
      this.boardPool = metres;
      this.ui.pool.value = metres ?? '';
      this.ui.reportNote.textContent = `Pool length ${metres === null ? 'cleared' : 'saved'}. Refresh to update distances.`;
    } catch (e) {
      this.ui.pool.value = this.boardPool ?? ''; // not the value that was refused
      this.showReportError(`Could not set the pool length: ${e.message}.`);
    }
  }

  /** As showPool, for the rest threshold. */
  showRest(seconds) {
    this.boardRest = seconds;
    if (document.activeElement !== this.ui.rest) this.ui.rest.value = seconds;
  }

  async readRest() {
    try {
      this.showRest(await swimRest(this.link));
    } catch {
      // as readPool
    }
  }

  async setRest() {
    this.showReportError('');
    this.ui.reportNote.textContent = '';
    try {
      const seconds = await swimRest(this.link, this.ui.rest.value);
      this.boardRest = seconds;
      this.ui.rest.value = seconds;
      this.ui.reportNote.textContent = 'Rest time saved. It applies from the next recording, and to a stored swim if the board restarts.';
    } catch (e) {
      this.ui.rest.value = this.boardRest ?? ''; // not the value that was refused
      this.showReportError(`Could not set the rest time: ${e.message}.`);
    }
  }

  /** Reads `swim report` into the table. On any failure the previous table stays. */
  async readReport() {
    if (!this.connected || this.swimBusy) return;
    this.swimBusy = true;
    this.showReportError('');
    this.ui.reportNote.textContent = 'Reading the report…';
    this.render();
    try {
      this.report = await readSwimReport(this.link);
      this.showReport();
      this.saved.setSaving(this.report.saving?.state ?? null);
    } catch (e) {
      this.showReportError(`No new report: ${e.message}.`);
      this.ui.reportNote.textContent = this.report ? 'The table shows the previous report.' : '';
    } finally {
      this.swimBusy = false;
      this.render();
    }
  }

  /** The saved reports' storage warning, as one line under the live report. */
  showStorage() {
    const warning = this.saved?.warning ?? null;
    this.ui.reportStorage.textContent = warning ?? '';
    this.ui.reportStorage.hidden = !warning;
  }

  /** Shows this.report. The only writer of the summary, so a table that is kept keeps its
   *  totals and warnings; status messages go to the note. */
  showReport() {
    const { ui } = this;
    const { position, pool, lengths } = this.report;
    this.showPool(pool);
    ui.position.textContent = position === '?' ? 'Position not detected yet' : `Position: ${position}`;
    ui.reportBlock.innerHTML = summaryHtml(reportSummary(this.report), { position });
    ui.reportBlock.hidden = false;
    ui.reportSummary.textContent = reportLine(this.report, new Date().toLocaleTimeString());
    ui.reportNote.textContent = '';
    fillReportTable(ui.reportHead, ui.reportBody, this.report);
    ui.reportScroll.hidden = lengths.length === 0;
    ui.reportCsv.hidden = false;
  }

  /* ---------- actions ---------- */

  /** Runs one action with this card's buttons locked; shows its error on the card. */
  async action(fn) {
    this.busy = true;
    this.showError('');
    this.update();
    try {
      await fn();
    } catch (e) {
      this.showError(e.message);
    } finally {
      this.busy = false;
      this.update();
    }
  }

  /** Sends `rec start`; resolves to the board's error text, or null once it is recording. */
  async sendStart(force) {
    const lines = await this.link.command(`rec start ${this.host.rate()}${force ? ' force' : ''}`);
    const err = lines.map(parseError).find((e) => e !== null) ?? null;
    if (err && /already recording/.test(err)) {
      await this.refresh(); // the page was behind the board: show the recording that is running
      return null;
    }
    if (!err) await this.refresh();
    return err;
  }

  /** What a forced start would delete, from a fresh list: {victim} (null on older firmware) or
   *  {error} when it cannot be known. */
  async forceChoice() {
    const ok = await this.readList();
    return forceChoice(this.recList, ok);
  }

  async start() {
    let err = await this.sendStart(false);
    if (isStorageFull(err)) {
      const choice = await this.forceChoice();
      if (choice.error) throw new Error(`Could not start: ${choice.error}.`);
      if (!confirm(forcePrompt(this.title, choice.victim))) return;
      err = await this.sendStart(true);
    }
    if (err) throw new Error(`Could not start: ${err}.`);
  }

  async stop() {
    const lines = await this.link.command('rec stop');
    const err = lines.map(parseError).find((e) => e !== null);
    if (err) throw new Error(`Could not stop: ${err}.`);
    await this.refresh();
  }

  /** Turns the board off after asking. The board stops and saves a running recording itself,
   *  then drops the link; the card then offers Reconnect. */
  async powerOff() {
    if (!this.connected || this.busy) return;
    const note = this.recording ? ' Its recording will be stopped and saved.' : '';
    if (!confirm(`Turn off ${this.title}?${note}\n\nPress its USR button or shake it hard to turn it on again.`)) return;
    try {
      await this.link.send('power off');
    } catch (e) {
      this.showError(`Could not turn off: ${e.message}.`);
    }
  }

  async del() {
    const s = this.status;
    if (s && !s.downloaded && !s.damaged && s.state !== 'idle' &&
        !confirm(`The recording on ${this.title} has not been downloaded. Delete it from the board anyway?`)) {
      return;
    }
    const lines = await this.link.command('rec erase');
    const err = lines.map(parseError).find((e) => e !== null);
    if (err) throw new Error(`Could not delete: ${err}.`);
    await this.refresh();
  }

  /** Deletes one recording of the list (`rec erase <n>`), after asking. */
  async deleteRecording(number) {
    const r = this.recList?.recordings.find((x) => x.number === number);
    if (!r || !confirm(deletePrompt(this.title, r))) return;
    const lines = await this.link.command(`rec erase ${number}`);
    const err = lines.map(parseError).find((e) => e !== null);
    if (err) {
      await this.readList();
      throw new Error(`Could not delete recording ${number}: ${err}.`);
    }
    await this.refresh();
    await this.readList();
  }

  setProgress(f, text) {
    this.ui.fill.style.width = `${(f * 100).toFixed(1)}%`;
    this.ui.rope.setAttribute('aria-valuenow', String(Math.round(f * 100)));
    this.ui.transferText.textContent = text;
  }

  /** The one recording of older firmware. */
  async download() {
    const s = await this.refresh();
    if (!s || s.damaged || !(s.state === 'stored' || s.state === 'incomplete') || s.samples === 0) {
      throw new Error('There is no recording on the board to download.');
    }
    await this.save(s, null);
  }

  /** One recording of the list, by number (`rec read <n> …`). */
  async downloadRecording(number) {
    await this.readList();
    const r = this.recList?.recordings.find((x) => x.number === number);
    if (!r) throw new Error(`Recording ${number} is no longer on the board.`);
    if (r.state === 'recording' || r.samples === 0) throw new Error(`Recording ${number} has nothing to download yet.`);
    await this.save(r, number);
    await this.readList(); // it now shows as downloaded
  }

  /** Downloads s ({samples, rateHz, seconds}) and saves it as CSV; number null for the newest. */
  async save(s, number) {
    await this.readLabel(); // the CSV carries the board's label as it is now
    const total = s.samples * SAMPLE_SIZE;
    const say = (t) => (number === null ? t[0].toUpperCase() + t.slice(1) : `Recording ${number}: ${t}`);
    const t0 = performance.now();
    this.quietData = 0;
    this.ui.transfer.hidden = false;
    this.setProgress(0, say(`downloading ${size(total)}…`));
    let bytes;
    try {
      bytes = await downloadAll(this.link, total, (f) => {
        const secs = (performance.now() - t0) / 1000;
        const left = f > 0 ? secs / f - secs : 0;
        this.setProgress(f, say(`${Math.round(f * 100)}%, ${size(Math.round(f * total))} of ${size(total)}, ${clock(left)} left`));
      }, number);
    } catch (e) {
      this.setProgress(0, '');
      this.ui.transfer.hidden = true;
      throw new Error(`${e.message}. Nothing was saved; the recording is still on the board.`);
    }
    const secs = (performance.now() - t0) / 1000;
    const meta = {
      board: this.name, label: this.label, rateHz: s.rateHz, samples: s.samples,
      durationS: durationOf(s), firmware: FIRMWARE,
    };
    const csv = toCsv(meta, decodeSamples(bytes));
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([csv], { type: 'text/csv' }));
    a.download = fileName(this.name, this.label, new Date(), number);
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 10000);
    this.setProgress(1, say(`downloaded ${size(total)} in ${secs.toFixed(1)} s (${size(Math.round(total / secs))}/s). ` +
      `Saved ${a.download}, ${size(csv.length)}, ${num(s.samples)} samples.`));
    this.log(`downloaded ${num(total)} bytes in ${this.quietData} checked lines`, 'note');
    await this.refresh();
  }
}

export { BoardLink };
