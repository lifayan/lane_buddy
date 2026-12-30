// The report screen's Temperatures section: a line chart of a saved report's readings (IMU and
// chip on one °C axis, minutes from the recording's start across, swim lengths shaded), then the
// table of the readings, which is also the chart's table view. tempsChart and tempsSectionHtml are
// DOM-free; showTemps puts the section on the page and adds the hover and keyboard readout. The
// app's ui/TempsChart.kt draws the same.
import { oneDecimal } from './report-temps.js';

const UNKNOWN = '—';
/* The chart in viewBox units; the SVG scales to the page's width. */
const W = 320;
const H = 180;
const PAD = { left: 28, right: 70, top: 18, bottom: 26 };
const PLOT_W = W - PAD.left - PAD.right;
const PLOT_H = H - PAD.top - PAD.bottom;
const LABEL_GAP = 13; // end labels closer than this are left to the legend
export const SERIES = [{ key: 'imu', name: 'IMU' }, { key: 'chip', name: 'Chip' }];

const two = (n) => String(n).padStart(2, '0');
const degrees = (c) => (c === null ? UNKNOWN : oneDecimal(c));
const round = (x) => Math.round(x * 10) / 10;

/** M:SS from the recording's start, H:MM:SS from an hour. */
export function clockText(t) {
  const s = Math.round(t);
  const m = Math.floor(s / 60);
  return m >= 60 ? `${Math.floor(m / 60)}:${two(m % 60)}:${two(s % 60)}` : `${m}:${two(s % 60)}`;
}

/* A clean step giving at most `ticks` steps over span. */
function niceStep(span, ticks, steps) {
  return steps.find((s) => span / s <= ticks) ?? steps.at(-1);
}

const DEGREE_STEPS = [0.5, 1, 2, 5, 10, 20, 50];
const MINUTE_STEPS = [0.5, 1, 2, 5, 10, 15, 20, 30, 60, 120];

/** The length number of a reading's time, or null outside every length. */
export function lengthAt(t, lengths) {
  const i = lengths.findIndex((l) => t >= l.start && t <= l.start + l.secs);
  return i < 0 ? null : (lengths[i].n ?? i + 1);
}

/** The chart's geometry: {series: [{key, name, path, dots, end}], bands, xTicks, yTicks, x(t),
 *  y(c)}, in viewBox units. A `?` reading breaks its line; a reading alone between breaks is a
 *  dot. */
export function tempsChart(readings, lengths) {
  const values = readings.flatMap((r) => [r.imu, r.chip]).filter((v) => v !== null);
  let lo = values.length ? Math.min(...values) : 20;
  let hi = values.length ? Math.max(...values) : 30;
  if (hi - lo < 2) { lo -= 1; hi += 1; }
  const yStep = niceStep(hi - lo, 5, DEGREE_STEPS);
  const yMin = Math.floor(lo / yStep) * yStep;
  const yMax = Math.ceil(hi / yStep) * yStep;
  const lastLength = lengths.at(-1);
  const tMax = Math.max(60, readings.at(-1)?.t ?? 0, lastLength ? lastLength.start + lastLength.secs : 0);
  const xStep = niceStep(tMax / 60, 6, MINUTE_STEPS);

  const x = (t) => round(PAD.left + (t / tMax) * PLOT_W);
  const y = (c) => round(PAD.top + (1 - (c - yMin) / (yMax - yMin)) * PLOT_H);

  const series = SERIES.map(({ key, name }) => {
    const pieces = [];
    let piece = [];
    for (const r of readings) {
      if (r[key] === null) {
        if (piece.length) pieces.push(piece);
        piece = [];
      } else {
        piece.push(r);
      }
    }
    if (piece.length) pieces.push(piece);
    const path = pieces.filter((p) => p.length > 1)
      .map((p) => p.map((r, i) => `${i ? 'L' : 'M'}${x(r.t)} ${y(r[key])}`).join(' ')).join(' ');
    const dots = pieces.filter((p) => p.length === 1).map(([r]) => ({ cx: x(r.t), cy: y(r[key]) }));
    const last = [...readings].reverse().find((r) => r[key] !== null);
    return { key, name, path, dots, end: last ? { value: last[key], y: y(last[key]) } : null };
  });
  const [a, b] = series.map((s) => s.end);
  if (a && b && Math.abs(a.y - b.y) < LABEL_GAP) series.forEach((s) => { s.end = null; });

  const ticks = (from, to, step, at) => {
    const got = [];
    for (let v = from; v <= to + step / 1000; v += step) got.push({ value: round(v), at: at(v) });
    return got;
  };
  return {
    series,
    bands: lengths.map((l) => ({ x: x(l.start), width: Math.max(0.5, round(x(l.start + l.secs) - x(l.start))) })),
    xTicks: ticks(0, tMax / 60, xStep, (m) => x(m * 60)),
    yTicks: ticks(yMin, yMax, yStep, y),
    x,
    y,
  };
}

const esc = (text) => String(text).replace(/[&<>"']/g,
  (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const num = (v) => String(v);

function svgHtml(c) {
  const left = PAD.left;
  const right = W - PAD.right;
  const bottom = H - PAD.bottom;
  const grid = c.yTicks.map((t) => `<line class="temps-grid" x1="${left}" x2="${right}" y1="${t.at}" y2="${t.at}"/>` +
    `<text class="temps-tick" x="${left - 5}" y="${t.at}" text-anchor="end" dominant-baseline="middle">${num(t.value)}</text>`).join('');
  const xTicks = c.xTicks.map((t) =>
    `<text class="temps-tick" x="${t.at}" y="${bottom + 13}" text-anchor="middle">${num(t.value)}</text>`).join('');
  const bands = c.bands.map((b) =>
    `<rect class="temps-band" x="${b.x}" y="${PAD.top}" width="${b.width}" height="${PLOT_H}"/>`).join('');
  const lines = c.series.map((s) => (s.path ? `<path class="temps-line temps-line-${s.key}" d="${s.path}"/>` : '') +
    s.dots.map((d) => `<circle class="temps-dot temps-dot-${s.key}" cx="${d.cx}" cy="${d.cy}" r="4"/>`).join('')).join('');
  const ends = c.series.filter((s) => s.end).map((s) =>
    `<line class="temps-endkey temps-line-${s.key}" x1="${right + 5}" x2="${right + 13}" y1="${s.end.y}" y2="${s.end.y}"/>` +
    `<text class="temps-end" x="${right + 16}" y="${s.end.y}" dominant-baseline="middle">${esc(s.name)} ${degrees(s.end.value)}°</text>`).join('');
  return `<svg class="temps-svg" viewBox="0 0 ${W} ${H}" role="img" aria-label="IMU and chip temperature in °C over the recording, in minutes; swim lengths shaded. The readings are in the table below." focusable="false">` +
    bands + grid +
    `<line class="temps-axis" x1="${left}" x2="${right}" y1="${bottom}" y2="${bottom}"/>` +
    `<text class="temps-tick" x="${left - 5}" y="${PAD.top - 8}" text-anchor="end">°C</text>` +
    `<text class="temps-tick" x="${right + 5}" y="${bottom + 13}">min</text>` +
    xTicks + lines + ends +
    `<line class="temps-cross" x1="0" x2="0" y1="${PAD.top}" y2="${bottom}" visibility="hidden"/>` +
    c.series.map((s) => `<circle class="temps-hover temps-dot-${s.key}" r="4" visibility="hidden"/>`).join('') +
    '</svg>';
}

const LEGEND = '<ul class="temps-legend">' +
  SERIES.map((s) => `<li><span class="temps-key temps-key-${s.key}" aria-hidden="true"></span><span class="temps-key-name">${s.name}</span></li>`).join('') +
  '<li><span class="temps-key temps-key-band" aria-hidden="true"></span><span class="temps-key-name">Swim lengths</span></li></ul>';

function tableHtml(readings, lengths) {
  const rows = readings.map((r) => {
    const n = lengthAt(r.t, lengths);
    return `<tr class="temps-row"><td>${clockText(r.t)}</td><td>${degrees(r.imu)}</td><td>${degrees(r.chip)}</td><td>${n ?? ''}</td></tr>`;
  }).join('');
  return '<div class="temps-scroll"><table class="report-table temps-table">' +
    '<thead><tr><th scope="col">From start</th><th scope="col">IMU °C</th><th scope="col">Chip °C</th><th scope="col">Length</th></tr></thead>' +
    `<tbody>${rows}</tbody></table></div>`;
}

/** The section's HTML; '' without readings (older firmware, or none saved). lengths: the report's
 *  ({n, start, secs}), on the readings' time base. */
export function tempsSectionHtml(readings, lengths) {
  if (!readings?.length) return '';
  const count = `${readings.length} ${readings.length === 1 ? 'reading' : 'readings'}`;
  return '<h3 class="temps-title">Temperatures</h3>' +
    `<p class="temps-note">${count}, minutes from the start</p>` + LEGEND +
    `<div class="temps-chart" tabindex="0" role="group" aria-label="Temperature chart, use the arrow keys">${svgHtml(tempsChart(readings, lengths))}` +
    '<div class="temps-tip" aria-hidden="true" hidden></div><p class="sr temps-live" role="status"></p></div>' +
    tableHtml(readings, lengths);
}

/** The readout of a reading, the same words as the app's: the sensors, then the time from the
 *  start (not a time of day) and the length it falls in. */
export function readoutText(r, lengths) {
  return readoutParts(r, lengths).join(', ');
}

function readoutParts(r, lengths) {
  const n = lengthAt(r.t, lengths);
  return [...SERIES.map((s) => (r[s.key] === null ? `${s.name} —` : `${s.name} ${degrees(r[s.key])} °C`)),
    `+${clockText(r.t)} from start${n === null ? '' : `, length ${n}`}`];
}

/* The pointer's tooltip: the readout's parts a line each, each sensor keyed by its line colour. */
function tipHtml(r, lengths) {
  const parts = readoutParts(r, lengths);
  return SERIES.map((s, k) => `<p><span class="temps-tipkey temps-key-${s.key}" aria-hidden="true"></span>${esc(parts[k])}</p>`).join('') +
    `<p class="temps-tip-time">${esc(parts.at(-1))}</p>`;
}

/** Puts the section in el (hidden without readings), with a crosshair readout that follows the
 *  pointer or the arrow keys to the nearest reading. */
export function showTemps(el, readings, lengths) {
  el.innerHTML = tempsSectionHtml(readings, lengths);
  el.hidden = !el.innerHTML;
  if (el.hidden) return;
  const chart = tempsChart(readings, lengths);
  const box = el.querySelector('.temps-chart');
  const svg = box.querySelector('svg');
  const tip = box.querySelector('.temps-tip');
  const live = box.querySelector('.temps-live'); // announced on keyboard moves only
  const cross = svg.querySelector('.temps-cross');
  const marks = [...svg.querySelectorAll('.temps-hover')];
  let at = -1;

  const point = (i, keyboard = false) => {
    at = Math.max(0, Math.min(readings.length - 1, i));
    const r = readings[at];
    const cx = chart.x(r.t);
    cross.setAttribute('x1', cx);
    cross.setAttribute('x2', cx);
    cross.setAttribute('visibility', 'visible');
    SERIES.forEach((s, k) => {
      const m = marks[k];
      m.setAttribute('visibility', r[s.key] === null ? 'hidden' : 'visible');
      if (r[s.key] !== null) {
        m.setAttribute('cx', cx);
        m.setAttribute('cy', chart.y(r[s.key]));
      }
    });
    tip.innerHTML = tipHtml(r, lengths);
    if (keyboard) live.textContent = readoutText(r, lengths);
    tip.hidden = false;
    const scale = svg.getBoundingClientRect().width / W;
    const px = cx * scale;
    const right = px > box.clientWidth / 2;
    tip.style.left = right ? '' : `${px + 10}px`;
    tip.style.right = right ? `${box.clientWidth - px + 10}px` : '';
  };
  const hide = () => {
    at = -1;
    tip.hidden = true;
    cross.setAttribute('visibility', 'hidden');
    marks.forEach((m) => m.setAttribute('visibility', 'hidden'));
  };
  const nearest = (clientX) => {
    const rect = svg.getBoundingClientRect();
    const vx = ((clientX - rect.left) / rect.width) * W;
    let best = 0;
    readings.forEach((r, i) => {
      if (Math.abs(chart.x(r.t) - vx) < Math.abs(chart.x(readings[best].t) - vx)) best = i;
    });
    return best;
  };
  box.addEventListener('pointermove', (e) => point(nearest(e.clientX)));
  box.addEventListener('pointerleave', () => { if (document.activeElement !== box) hide(); });
  box.addEventListener('focus', () => point(at < 0 ? readings.length - 1 : at, true));
  box.addEventListener('blur', hide);
  box.addEventListener('keydown', (e) => {
    const step = { ArrowLeft: -1, ArrowRight: 1, Home: -Infinity, End: Infinity }[e.key];
    if (step === undefined) return;
    e.preventDefault();
    point(Number.isFinite(step) ? at + step : step < 0 ? 0 : readings.length - 1, true);
  });
}
