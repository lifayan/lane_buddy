// The board's saved swim reports (`report list|show|delete|pool`), its clock and temperature:
// the commands, and the "Saved reports" part of a board's card. Line formats are in protocol.js.
import {
  parseClockLine, parseTempLine, parseReportListLine, parseReportTempLine, parseReportReply,
} from './protocol.js';
import { downloadReport } from './report-csv.js';
import { collectReport, reportSummary, fillReportTable } from './swim.js';

const NUMBER = /^\d+(\.\d+)?$/;
const QUIET_MS = 10000;
const DELETE_QUIET_MS = 60000; // "delete all" erases sector by sector before it answers
const RETRY_MS = 3000;         // a swim just stopped is "in progress" until the board has settled it
const RETRIES = 20;

/* The reply lines up to the one isLast accepts, or the board's `report: error` thrown. */
async function ask(shell, text, isLast, quiet = QUIET_MS) {
  const failed = (line) => parseReportReply(line)?.kind === 'error';
  const lines = await shell.command(text, (line) => isLast(line) || failed(line), quiet);
  if (failed(lines.at(-1))) throw new Error(parseReportReply(lines.at(-1)).reason);
  return lines;
}

/** {reports, full} from `report list`. */
export async function readReportList(shell) {
  const lines = await ask(shell, 'report list', (l) => parseReportListLine(l)?.kind === 'end');
  const got = lines.map(parseReportListLine).filter(Boolean);
  const reports = got.filter((l) => l.kind === 'report');
  const end = got.at(-1);
  if (reports.length !== end.count) throw new Error('the list arrived incomplete, refresh it again');
  return { reports, full: end.full };
}

/** {info, temp, report} from `report show <n>`: its list line, its temperatures and the report
 *  as `swim report` gives it. */
export async function readSavedReport(shell, number) {
  const lines = await ask(shell, `report show ${number}`, (l) => /^swim end /.test(l));
  const info = lines.map(parseReportListLine).find((l) => l?.number === number);
  const temp = lines.map(parseReportTempLine).find(Boolean);
  const report = collectReport(lines);
  if (!info || !temp || !report) throw new Error('the report arrived incomplete, open it again');
  return { info, temp, report };
}

/** True for the error of a report that changed while the board was reading it. */
export const isChanged = (error) => error.message.startsWith('report changed');

/** `report delete <n>`, or with 'all' every report not being recorded. */
export async function deleteReport(shell, number) {
  const done = number === 'all' ? 'deletedAll' : 'deleted';
  await ask(shell, `report delete ${number}`, (l) => parseReportReply(l)?.kind === done, DELETE_QUIET_MS);
}

/** Sets a saved report's pool ('' forgets it); resolves to the metres the board holds. */
export async function setReportPool(shell, number, text) {
  const value = text.trim();
  if (value && !NUMBER.test(value)) throw new Error('the pool length must be a number of metres');
  const lines = await ask(shell, `report pool ${number} ${value || 'off'}`,
    (l) => parseReportReply(l)?.kind === 'pool');
  return parseReportReply(lines.at(-1)).metres;
}

/** Sets the board's clock to this time (ms since 1970). */
export async function setClock(shell, now = Date.now()) {
  const lines = await shell.command(`clock set ${Math.floor(now / 1000)}`,
    (l) => parseClockLine(l) !== null, 3000);
  const { error } = parseClockLine(lines.at(-1));
  if (error) throw new Error(error);
}

/** {imu, chip} from `temp`, null for firmware without the command. */
export async function readTemp(shell) {
  const lines = await shell.command('temp', (l) => parseTempLine(l) !== null || l.startsWith('temp: '), 3000);
  return parseTempLine(lines.at(-1));
}

/* ---------- texts ---------- */

const degrees = (c) => (c === null ? '?' : c.toFixed(1));

/** The live temperature while recording. */
export const liveTempText = ({ imu, chip }) => `Temperature: IMU ${degrees(imu)} °C, chip ${degrees(chip)} °C`;

/** A saved report's temperatures. */
export function tempText({ imu, chip }) {
  const sensor = (name, t) => `${name} ${degrees(t.median)} °C (start ${degrees(t.start)}, end ${degrees(t.end)})`;
  const parts = [imu && sensor('IMU', imu), chip && sensor('Chip', chip)].filter(Boolean);
  return parts.length ? `${parts.join(' · ')}.` : 'No temperatures saved.';
}

/** A report's start in local time. */
export const whenText = (time) =>
  time === null ? 'time unknown' : new Date(time).toLocaleString([], { dateStyle: 'medium', timeStyle: 'short' });

/** The card's warning, from the list's "full" and what `swim report` last said of saving. */
export function storageWarning(full, saving) {
  if (full || saving === 'full') return 'Report storage full — delete some reports';
  return saving === 'error' ? 'Report not saved (storage error)' : '';
}

/* ---------- the card ---------- */

export class SavedReports {
  /** root: the card's .saved element. host: {shell, connected(), recording(), title(), name, label()}. */
  constructor(root, host) {
    this.host = host;
    const q = (sel) => root.querySelector(sel);
    this.ui = {
      refresh: q('.saved-refresh'), deleteAll: q('.saved-delete-all'), warning: q('.storage-warning'),
      note: q('.saved-note'), error: q('.saved-error'), list: q('.saved-list'), rows: q('.saved-list tbody'),
      opened: q('.opened'), title: q('.opened-title'), close: q('.opened-close'), csv: q('.opened-csv'),
      summary: q('.opened-summary'), temps: q('.opened-temps'), position: q('.opened-position'),
      pool: q('.opened-pool'), save: q('.opened-save'), scroll: q('.opened-scroll'),
      head: q('.opened thead tr'), body: q('.opened tbody'), reload: q('.saved-reload'),
    };
    this.reports = null; // the last complete list
    this.full = false;
    this.saving = null;  // 'saving' | 'full' | 'error' from `swim report`
    this.opened = null;  // what readSavedReport gave
    this.changed = 0;    // the report to offer a reload of
    this.pending = 0;    // tasks queued or running
    this.queue = Promise.resolve();
    this.timer = 0;
    this.retries = 0;
    this.ui.refresh.addEventListener('click', () => this.load());
    this.ui.deleteAll.addEventListener('click', () => this.removeAll());
    this.ui.close.addEventListener('click', () => this.show(null));
    this.ui.save.addEventListener('click', () => this.savePool());
    this.ui.csv.addEventListener('click', () => downloadReport(host.name, host.label(), this.opened));
    this.ui.pool.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') this.savePool();
    });
    this.ui.reload.addEventListener('click', () => this.open(this.changed));
  }

  /** Stops the retry timer; the card is going away. */
  close() {
    clearTimeout(this.timer);
  }

  /* One task at a time, with the buttons locked; an error is shown after `failed`. */
  task(failed, fn) {
    this.pending++;
    this.render();
    this.queue = this.queue.then(async () => {
      this.showError('');
      try {
        if (this.host.connected()) await fn();
      } catch (e) {
        if (this.host.connected()) this.showError(`${failed}: ${e.message}.`);
      } finally {
        this.pending--;
        this.ui.note.textContent = '';
        this.render();
      }
    });
    return this.queue;
  }

  showError(msg) {
    this.ui.error.textContent = msg;
    this.ui.error.hidden = !msg;
  }

  setSaving(state) {
    this.saving = state;
    this.render();
  }

  load() {
    clearTimeout(this.timer);
    return this.task('Could not read the saved reports', () => this.fetchList());
  }

  async fetchList() {
    const { reports, full } = await readReportList(this.host.shell);
    this.reports = reports;
    this.full = full;
    if (!full && this.saving === 'full') this.saving = null; // there is room again
    if (this.opened && !reports.some((r) => r.number === this.opened.info.number)) this.show(null);
    this.showRows();
    clearTimeout(this.timer);
    if (!this.host.recording() && reports.some((r) => r.status === 'in progress') && this.retries++ < RETRIES) {
      this.timer = setTimeout(() => this.load(), RETRY_MS);
    } else if (!reports.some((r) => r.status === 'in progress')) {
      this.retries = 0;
    }
  }

  open(number) {
    this.ui.note.textContent = `Reading report ${number}…`;
    this.ui.reload.hidden = true;
    return this.task('Could not open the report', () => this.fetchReport(number));
  }

  async fetchReport(number) {
    try {
      this.show(await readSavedReport(this.host.shell, number));
    } catch (e) {
      if (isChanged(e)) {
        this.changed = number;
        this.ui.reload.hidden = false;
      }
      throw e;
    }
  }

  /** Shows an opened report, or with null closes it. */
  show(opened) {
    const { ui } = this;
    this.opened = opened;
    ui.opened.hidden = !opened;
    ui.reload.hidden = true;
    this.showRows();
    if (!opened) return;
    const { info, temp, report } = opened;
    ui.title.textContent = `Report ${info.number}: ${whenText(info.time)}, ${info.status}`;
    ui.summary.textContent = reportSummary(report);
    ui.temps.textContent = tempText(temp);
    ui.position.textContent = report.position === '?' ? 'Position not detected' : `Position: ${report.position}`;
    ui.pool.value = report.pool ?? '';
    fillReportTable(ui.head, ui.body, report);
    ui.scroll.hidden = report.lengths.length === 0;
  }

  savePool() {
    if (!this.opened || this.ui.save.disabled) return undefined;
    const { info, report } = this.opened;
    const text = this.ui.pool.value;
    return this.task('Could not set the pool length', async () => {
      try {
        await setReportPool(this.host.shell, info.number, text);
      } catch (e) {
        this.ui.pool.value = report.pool ?? ''; // not the value that was refused
        throw e;
      }
      await this.fetchReport(info.number); // the distances changed
      await this.fetchList();
    });
  }

  remove(r) {
    if (!confirm(`Delete report ${r.number} (${whenText(r.time)}) from ${this.host.title()}?`)) return undefined;
    return this.task('Could not delete the report', async () => {
      await deleteReport(this.host.shell, r.number);
      if (this.opened?.info.number === r.number) this.show(null);
      await this.fetchList();
    });
  }

  removeAll() {
    if (!confirm(`Delete all saved reports from ${this.host.title()}?`)) return undefined;
    return this.task('Could not delete the reports', async () => {
      this.ui.note.textContent = 'Deleting…';
      try {
        await deleteReport(this.host.shell, 'all');
        this.show(null);
      } finally {
        await this.fetchList(); // some may be gone even when it failed
      }
    });
  }

  showRows() {
    const cell = (content) => {
      const td = document.createElement('td');
      td.append(content);
      return td;
    };
    const button = (text, act, kind = '') => {
      const b = document.createElement('button');
      b.textContent = text;
      b.className = kind;
      b.addEventListener('click', act);
      return b;
    };
    const reports = this.reports ?? [];
    this.ui.rows.replaceChildren(...[...reports].reverse().map((r) => { // newest first
      const row = document.createElement('tr');
      row.classList.toggle('open', this.opened?.info.number === r.number);
      const actions = document.createElement('div');
      actions.className = 'actions';
      const del = button('Delete', () => this.remove(r), 'danger');
      if (r.status === 'in progress') del.dataset.locked = 'true'; // the board refuses
      actions.append(button('Open', () => this.open(r.number)), del);
      row.append(cell(whenText(r.time)), cell(r.status), cell(String(r.lengths)),
        cell(r.metres === null ? '–' : `${r.metres.toLocaleString('en-US')} m`), cell(actions));
      return row;
    }));
    this.ui.list.hidden = reports.length === 0;
    this.render();
  }

  render() {
    const { ui } = this;
    const off = !this.host.connected() || this.pending > 0;
    ui.refresh.disabled = off;
    ui.deleteAll.disabled = off || !this.reports?.length;
    ui.rows.querySelectorAll('button').forEach((b) => { b.disabled = off || b.dataset.locked === 'true'; });
    ui.save.disabled = off || this.opened?.info.status === 'in progress';
    ui.pool.disabled = ui.save.disabled;
    ui.reload.disabled = off;
    const warning = storageWarning(this.full, this.saving);
    ui.warning.textContent = warning;
    ui.warning.hidden = !warning;
    if (this.reports?.length === 0 && !ui.note.textContent) ui.note.textContent = 'No saved reports.';
  }
}
