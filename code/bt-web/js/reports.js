// The board's saved swim reports (`report list|show|temps|delete|pool`), its clock and temperature:
// the commands, and SavedReports, which the Reports tab shows (report-view.js). Line formats are
// in protocol.js.
import {
  parseClockLine, parseTempLine, parseReportListLine, parseReportTempLine, parseReportReply, parseReportTempsLine,
} from './protocol.js';
import { downloadReport } from './report-csv.js';
import { collectReport } from './swim.js';
import { collectReportTemps, oneDecimal } from './report-temps.js';

const NUMBER = /^\d+(\.\d+)?$/;
const NOT_KNOWN = /command not found|unknown parameter|wrong parameter/; // older firmware's shell
const HELP_QUIET_MS = 500; // older firmware answers `report temps` with report's help text: give up soon after it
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

/** The readings [{t, imu, chip}] from `report temps <n>`; null on any failure, firmware without
 *  the command included: the report opens without them. */
export async function readReportTemps(shell, number) {
  try {
    const lines = await ask(shell, `report temps ${number}`,
      (l) => parseReportTempsLine(l)?.kind === 'end' || NOT_KNOWN.test(l),
      (got) => (got.some((l) => l.trim() === 'Subcommands:') ? HELP_QUIET_MS : QUIET_MS));
    return collectReportTemps(lines);
  } catch {
    return null;
  }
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

const degrees = (c) => (c === null ? '?' : oneDecimal(c));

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

/* ---------- one board's saved reports ---------- */

/** A board's saved reports: the list, the opened report and the tasks on them, one at a time.
 *  No DOM of its own: the Reports tab (report-view.js) shows it and is told of every change. */
export class SavedReports {
  /** host: {shell, connected(), recording(), title(), name, label(), changed()}; key: the board's id. */
  constructor(host, key) {
    this.host = host;
    this.key = key;
    this.reports = null; // the last complete list
    this.full = false;
    this.saving = null;  // 'saving' | 'full' | 'error' from `swim report`
    this.opened = null;  // what readSavedReport gave, with {readings} from readReportTemps
    this.reloadable = 0; // the report to offer a reload of
    this.wanted = null;  // the report open or opening: a read that ends later shows only this one
    this.note = '';      // what is being done
    this.reading = null; // the opened report's `report temps`, while on its way
    this.preparing = false; // Download is waiting for those readings
    this.error = '';
    this.pending = 0;    // tasks queued or running
    this.queue = Promise.resolve();
    this.timer = 0;
    this.retries = 0;
  }

  /** True while the board can take no command: not connected, or a task running. */
  get off() {
    return !this.host.connected() || this.pending > 0;
  }

  get warning() {
    return storageWarning(this.full, this.saving);
  }

  /** Stops the retry timer; the board is going away. */
  close() {
    clearTimeout(this.timer);
  }

  /** Tells the Reports tab to draw again. */
  render() {
    this.host.changed();
  }

  /* One task at a time, with the buttons locked; an error is shown after `failed`. */
  task(failed, fn) {
    this.pending++;
    this.render();
    this.queue = this.queue.then(async () => {
      this.error = '';
      try {
        if (this.host.connected()) await fn();
      } catch (e) {
        if (this.host.connected()) this.error = `${failed}: ${e.message}.`;
      } finally {
        this.pending--;
        this.note = '';
        this.render();
      }
    });
    return this.queue;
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
    if (!full && (this.saving === 'full' || this.saving === 'error')) this.saving = null; // there is room again
    if (!reports.some((r) => r.number === this.reloadable)) this.reloadable = 0; // deleted: nothing to reload
    if (this.opened && !reports.some((r) => r.number === this.opened.info.number)) this.show(null);
    this.render();
    clearTimeout(this.timer);
    if (!this.host.recording() && reports.some((r) => r.status === 'in progress') && this.retries++ < RETRIES) {
      this.timer = setTimeout(() => this.load(), RETRY_MS);
    } else if (!reports.some((r) => r.status === 'in progress')) {
      this.retries = 0;
    }
  }

  open(number) {
    this.wanted = number;
    this.note = `Reading report ${number}…`;
    this.reloadable = 0;
    return this.task('Could not open the report', () => this.fetchReport(number));
  }

  async fetchReport(number) {
    try {
      const opened = await readSavedReport(this.host.shell, number);
      if (this.wanted !== number) return;
      // shown now; the readings follow (a re-read keeps the ones it had until then)
      const had = this.opened?.info.number === number ? this.opened.readings ?? null : null;
      this.show({ ...opened, readings: had });
      const reading = readReportTemps(this.host.shell, number).then((readings) => {
        // a failed re-read keeps the readings shown
        if (this.wanted === number && this.opened?.info.number === number && (readings ?? had) !== had) {
          this.opened = { ...this.opened, readings: readings ?? had };
          this.render();
        }
      });
      this.reading = reading;
      try {
        await reading;
      } finally {
        if (this.reading === reading) this.reading = null;
      }
    } catch (e) {
      if (this.wanted !== number) return; // closed meanwhile: its error is not the list's
      if (isChanged(e)) this.reloadable = number;
      throw e;
    }
  }

  /** Shows an opened report, or with null closes it (a report offered for a reload stays offered). */
  show(opened) {
    this.opened = opened;
    if (opened) this.reloadable = 0;
    else this.wanted = null;
    this.render();
  }

  /** Saves the opened report's CSV, its readings included, as a file. Needs no board. While it
   *  waits for the readings it is `preparing`, and another tap does nothing. */
  async download(save = (opened) => downloadReport(this.host.name, this.host.label(), opened)) {
    if (this.preparing) return;
    if (this.reading) {
      this.preparing = true;
      this.render();
    }
    try {
      const opened = await this.readyToDownload();
      if (opened) save(opened);
    } finally {
      if (this.preparing) {
        this.preparing = false;
        this.render();
      }
    }
  }

  /** The opened report once its readings are in: a CSV built before would look like one from
   *  firmware without them. Resolves at once when none are on their way. */
  async readyToDownload() {
    const number = this.opened?.info.number;
    if (this.reading) await this.reading;
    return this.opened?.info.number === number ? this.opened : null;
  }

  /* After a change the board made: reads again with `read`, and if that fails says the change
   * was made and the re-read failed (the first failure only). Resolves false when it failed. */
  async reread(done, what, read) {
    try {
      await read();
      return true;
    } catch (e) {
      if (!this.error && this.host.connected()) this.error = `${done}; could not reload the ${what}: ${e.message}.`;
      return false;
    }
  }

  /** Sets the opened report's pool from the text typed ('' forgets it), then reads it again: the
   *  pool shows changed once the re-read has its distances. Resolves true when the board took the
   *  value, even if the re-read failed. */
  savePool(text) {
    if (!this.opened) return Promise.resolve(false);
    const { number } = this.opened.info;
    let set = false;
    return this.task('Could not set the pool length', async () => {
      await setReportPool(this.host.shell, number, text);
      set = true;
      // the distances changed; if they could not be read, the report is offered for a reload
      if (!await this.reread('Pool length saved', 'report', () => this.fetchReport(number)) && this.wanted === number) {
        this.reloadable = number;
      }
      await this.reread('Pool length saved', 'list', () => this.fetchList());
    }).then(() => set);
  }

  remove(number) {
    const r = this.reports?.find((x) => x.number === number) ??
      (this.opened?.info.number === number ? this.opened.info : null);
    if (!r || !confirm(`Delete report ${r.number} (${whenText(r.time)}) from ${this.host.title()}?`)) {
      return Promise.resolve();
    }
    return this.task('Could not delete the report', async () => {
      await deleteReport(this.host.shell, r.number);
      if (this.opened?.info.number === r.number) this.show(null);
      if (this.reloadable === r.number) this.reloadable = 0;
      await this.reread(`Report ${r.number} deleted`, 'list', () => this.fetchList());
    });
  }

  removeAll() {
    if (!confirm(`Delete all saved reports from ${this.host.title()}?`)) return Promise.resolve();
    return this.task('Could not delete the reports', async () => {
      this.note = 'Deleting…';
      try {
        await deleteReport(this.host.shell, 'all');
        this.show(null);
        this.reloadable = 0;
      } catch (e) {
        await this.fetchList().catch(() => {}); // some may be gone even when it failed
        throw e;
      }
      await this.reread('Reports deleted', 'list', () => this.fetchList());
    });
  }
}
