// The Reports tab: the boards' saved-report lists, grouped by board, and the report screen of an
// opened report (header date, swim icon with strokes and time span, coloured tiles, the table,
// the Temperatures section).
// The summary block is also the live report's on a board card. The HTML builders are DOM-free;
// ReportsView puts them on the page and routes the buttons to each board's SavedReports.
import { reportSummary } from './report-summary.js';
import { reportSummary as reportLine, fillReportTable } from './swim.js';
import { whenText, tempText } from './reports.js';
import { waterTemp } from './report-temps.js';
import { showTemps } from './temps-chart.js';

const DAYS = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];

/** Text made safe for HTML, attributes included. */
export const esc = (text) => String(text).replace(/[&<>"']/g,
  (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));

const SWIM_ICON = `<svg viewBox="0 0 32 32" width="34" height="34" fill="none" stroke="currentColor"
 stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" focusable="false">
 <circle cx="23" cy="8.5" r="2.8" fill="currentColor" stroke="none"/>
 <path d="M5 15.5l7.5-4.5 5 4-4.5 3"/>
 <path d="M3.5 21.5c2.2 0 2.2-1.6 4.4-1.6s2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6"/>
 <path d="M3.5 26.5c2.2 0 2.2-1.6 4.4-1.6s2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6"/>
</svg>`;

/* ---------- the summary block ---------- */

const positionText = (position) => (position === 'wrist' || position === 'head' ? position : 'position unknown');
const strokeText = ({ name, metres }) => (metres === null ? name : `${name} (${metres.toLocaleString('en-US')} m)`);

function tileHtml({ key, label, value, unit, sub }) {
  const number = `<span class="tile-value">${esc(value)}</span>` +
    (unit ? ` <span class="tile-unit">${esc(unit)}</span>` : '');
  return `<div class="tile tile-${key}"><dt>${esc(label)}</dt><dd>${number}</dd>` +
    (sub ? `<dd class="tile-sub">${esc(sub)}</dd>` : '') + '</div>';
}

/** The summary block of reportSummary's result; position as the report gives it. */
export function summaryHtml({ strokes, span, tiles }, { position }) {
  const list = strokes.length
    ? `<ul class="summary-strokes">${strokes.map((s) => `<li>${esc(strokeText(s))}</li>`).join('')}</ul>` : '';
  const when = span ? `<p class="summary-span">${esc(span.from)} – ${esc(span.to)}</p>` : '';
  return '<div class="summary-top">' +
    `<span class="swim-icon" aria-hidden="true">${SWIM_ICON}</span>` +
    `<div class="summary-what"><p class="summary-kind">Pool swim · ${esc(positionText(position))}</p>${list}${when}</div>` +
    `</div><dl class="tiles">${tiles.map(tileHtml).join('')}</dl>`;
}

/* ---------- the report screen's texts ---------- */

/** A saved report's start (ms since 1970), null when the board's clock was not set. */
export const reportStart = (info) => (info.time === null ? null : Date.parse(info.time));

/** "Tue, 29 Dec", local. */
export function headerDate(ms) {
  const at = new Date(ms);
  return `${DAYS[at.getDay()]}, ${at.getDate()} ${MONTHS[at.getMonth()]}`;
}

/** The report screen's heading: its date, or "Report N" when the time is unknown. */
export const screenTitle = (info) => (info.time === null ? `Report ${info.number}` : headerDate(reportStart(info)));

/** What the report screen redraws when the opened report changes from shown to opened: the
 *  report (title, lengths table), the pool field (another report, or the board's pool changed:
 *  never over text being typed otherwise) and the Temperatures section (the readings changed,
 *  or another report). The summary follows any of them. */
export function screenUpdate(shown, opened) {
  if (!shown || shown.info.number !== opened.info.number) return { report: true, pool: true, temps: true };
  return {
    report: shown.report !== opened.report || shown.info !== opened.info,
    pool: shown.report.pool !== opened.report.pool,
    temps: (shown.readings ?? null) !== (opened.readings ?? null),
  };
}

/* ---------- the list ---------- */

/** One group per board, titled by its label or else its name, reports newest first. Each board is
 *  {key, name, label, reports} plus what the list shows of it: off, note, error, warning,
 *  reloadable. */
export const reportGroups = (boards) =>
  boards.map((b) => ({ ...b, title: b.label || b.name, reports: [...(b.reports ?? [])].reverse() }));

const off = (on) => (on ? ' disabled' : '');
const distance = (r) => (r.metres === null ? 'pool unset' : `${r.metres.toLocaleString('en-US')} m`);

function rowHtml(g, r) {
  const at = `data-board="${esc(g.key)}"`;
  const what = `${r.status}, ${r.lengths} ${r.lengths === 1 ? 'length' : 'lengths'}, ${distance(r)}`;
  return '<li class="report-row">' +
    `<button class="report-open" ${at} data-open="${r.number}"${off(g.off)}>` +
    `<span class="report-when">${esc(whenText(r.time))}</span>` +
    `<span class="report-what">${esc(what)}</span><span class="chevron" aria-hidden="true">›</span></button>` +
    `<button class="danger report-delete" ${at} data-delete="${r.number}"` +
    ` aria-label="Delete report ${r.number}"${off(g.off || r.status === 'in progress')}>Delete</button></li>`;
}

/** The Reports tab's list, as reportGroups gives it. A board heading shows with two or more
 *  boards; with one it is there for screen readers only. Refresh list and Delete all go together,
 *  on the heading's line or, when it is long, on the next. */
export function listHtml(groups) {
  const many = groups.length > 1;
  return groups.map((g, i) => {
    const at = `data-board="${esc(g.key)}"`;
    const loaded = g.reports.length > 0;
    const note = g.note || (g.loaded && !loaded ? 'No saved reports.' : '');
    return `<section class="block rs report-group" aria-labelledby="rg-${i}">` +
      `<div class="row group-head"><h3 class="group-title${many ? '' : ' sr'}" id="rg-${i}">${esc(g.title)}</h3>` +
      `<span class="group-actions"><button class="group-refresh" ${at} data-act="refresh"${off(g.off)}>Refresh list</button>` +
      `<button class="danger" ${at} data-act="delete-all"${off(g.off || !loaded)}>Delete all</button></span></div>` +
      (g.warning ? `<p class="storage-warning" role="alert">${esc(g.warning)}</p>` : '') +
      (note ? `<p class="saved-note quiet">${esc(note)}</p>` : '') +
      (g.error ? `<p class="saved-error" role="alert">${esc(g.error)}</p>` : '') +
      (g.reloadable ? `<button ${at} data-reload="${g.reloadable}"${off(g.off)}>Reload report ${g.reloadable}</button>` : '') +
      (loaded ? `<ul class="report-rows">${g.reports.map((r) => rowHtml(g, r)).join('')}</ul>` : '') +
      '</section>';
  }).join('');
}

/* ---------- on the page ---------- */

/** The Download button and share icon while Download waits for the readings: they say so, and
 *  are aria-disabled="true" (another tap does nothing: download() ignores it); kept focusable. */
export function showPreparing(csv, share, preparing) {
  const text = preparing ? 'Preparing…' : 'Download report';
  csv.textContent = text;
  share.setAttribute('aria-label', text);
  share.title = text;
  for (const b of [csv, share]) {
    if (preparing) b.setAttribute('aria-disabled', 'true');
    else b.removeAttribute('aria-disabled');
  }
}

export class ReportsView {
  constructor() {
    const $ = (id) => document.getElementById(id);
    this.ui = {
      list: $('reports-list'), groups: $('report-groups'), empty: $('reports-empty'),
      screen: $('report-screen'), title: $('rs-title'), board: $('rs-board'), back: $('rs-back'),
      share: $('rs-share'), summary: $('rs-summary'), detail: $('rs-detail'), error: $('rs-error'),
      note: $('rs-note'), reload: $('rs-reload'), pool: $('rs-pool'), save: $('rs-save'), csv: $('rs-csv'), del: $('rs-delete'),
      scroll: $('rs-scroll'), temps: $('rs-temps'), head: document.querySelector('#rs-scroll thead tr'),
      body: document.querySelector('#rs-scroll tbody'),
    };
    /** @type {import('./reports.js').SavedReports[]} */
    this.boards = [];
    this.current = null; // the board whose report the screen shows, or is opening
    this.shown = null;   // the opened report on the screen
    this.html = '';
    const { ui } = this;
    ui.groups.addEventListener('click', (e) => this.onListClick(e));
    ui.back.addEventListener('click', () => this.back());
    const download = () => this.current?.download();
    ui.share.addEventListener('click', download);
    ui.csv.addEventListener('click', download);
    ui.save.addEventListener('click', () => this.savePool());
    ui.pool.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') this.savePool();
    });
    ui.reload.addEventListener('click', () => {
      const saved = this.current;
      if (saved?.reloadable && !ui.reload.disabled) saved.open(saved.reloadable);
    });
    ui.del.addEventListener('click', () => this.deleteOpened());
    this.render();
  }

  add(saved) {
    this.boards.push(saved);
    this.render();
  }

  remove(saved) {
    this.boards.splice(this.boards.indexOf(saved), 1);
    if (this.current === saved) this.current = null;
    this.render();
  }

  onListClick(e) {
    const b = e.target.closest('button[data-board]');
    const saved = b && this.boards.find((s) => s.key === b.dataset.board);
    if (!saved || b.disabled) return;
    if (b.dataset.open || b.dataset.reload) {
      this.current = saved;
      saved.show(null); // a read finishing for a report closed before must not show first
      saved.open(Number(b.dataset.open || b.dataset.reload));
    } else if (b.dataset.delete) {
      saved.remove(Number(b.dataset.delete));
    } else if (b.dataset.act === 'refresh') {
      saved.load();
    } else if (b.dataset.act === 'delete-all') {
      saved.removeAll();
    }
  }

  back() {
    const saved = this.current;
    this.current = null;
    const number = saved?.opened?.info.number;
    saved?.show(null);
    this.render();
    this.ui.groups.querySelector(`button[data-board="${CSS.escape(saved?.key ?? '')}"][data-open="${number}"]`)?.focus();
  }

  savePool() {
    const saved = this.current;
    if (!saved?.opened || this.ui.save.disabled) return;
    const { number } = saved.opened.info;
    saved.savePool(this.ui.pool.value).then(() => {
      // the pool the report shows: the new one once the re-read has its distances, else the old
      if (saved.opened?.info.number === number) this.ui.pool.value = saved.opened.report.pool ?? '';
    });
  }

  /* Delete on the report screen; once the report is gone, focus goes to its board's list. */
  deleteOpened() {
    const saved = this.current;
    const number = saved?.opened?.info.number;
    if (number === undefined) return;
    saved.remove(number).then(() => {
      if (this.current !== saved || saved.opened) return; // not deleted, or another report opened
      this.current = null;
      this.render();
      const at = `[data-board="${CSS.escape(saved.key)}"]`;
      const go = this.ui.groups.querySelector(`button${at}[data-open]:not(:disabled)`) ??
        this.ui.groups.querySelector(`button${at}[data-act="refresh"]`);
      go?.focus();
    });
  }

  render() {
    const { ui } = this;
    const screen = this.current?.opened ? this.current : null;
    const groups = reportGroups(this.boards.map((s) => ({
      key: s.key, name: s.host.name, label: s.host.label(), reports: s.reports, loaded: s.reports !== null,
      off: s.off, note: s.note, warning: s.warning, reloadable: s.reloadable,
      error: s === screen ? '' : s.error,
    })));
    const html = listHtml(groups);
    if (html !== this.html) { // unchanged: keep the focus where it is
      this.html = html;
      ui.groups.innerHTML = html;
    }
    ui.empty.hidden = this.boards.length > 0;
    ui.list.hidden = !!screen;
    ui.screen.hidden = !screen;
    if (screen) this.renderScreen(screen);
    else this.shown = null;
  }

  renderScreen(saved) {
    const { ui } = this;
    const opened = saved.opened;
    const { info, temp, report, readings = null } = opened;
    const update = screenUpdate(this.shown, opened);
    if (update.report || update.temps) {
      const fresh = this.shown === null;
      this.shown = opened;
      const water = waterTemp(readings, report.lengths);
      const summary = reportSummary(report, { startMs: reportStart(info), temps: temp, water });
      ui.summary.innerHTML = summaryHtml(summary, { position: report.position });
      const temps = summary.tiles.some((t) => t.key === 'temp') ? '' : ` ${tempText(temp)}`;
      ui.detail.textContent = `${reportLine(report)}${temps}`;
      if (update.report) {
        ui.title.textContent = screenTitle(info);
        fillReportTable(ui.head, ui.body, report);
        ui.scroll.hidden = report.lengths.length === 0;
      }
      if (update.pool) ui.pool.value = report.pool ?? ''; // not over the text being typed
      if (update.temps) showTemps(ui.temps, readings, report.lengths);
      if (fresh) ui.title.focus();
    }
    ui.board.textContent = `${saved.host.title()} · report ${info.number}, ${info.status}` +
      (info.time === null ? ', time unknown' : '');
    ui.error.textContent = saved.error;
    ui.error.hidden = !saved.error;
    ui.note.textContent = saved.note;
    ui.reload.hidden = !saved.reloadable;
    ui.reload.textContent = `Reload report ${saved.reloadable}`;
    ui.reload.disabled = saved.off;
    showPreparing(ui.csv, ui.share, saved.preparing);
    ui.save.disabled = saved.off || info.status === 'in progress';
    ui.pool.disabled = ui.save.disabled;
    ui.del.disabled = ui.save.disabled;
  }
}
