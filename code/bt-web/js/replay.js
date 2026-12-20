// Replay tab: open a recording CSV and play it back through the live charts.
import { parseCsv } from './csv.js';
import { current, show } from './tabs.js';
import { LivePanel } from './chart.js';
import { magnitudes, bucketMinMax, windowRange, formatTime } from './replay-model.js';

const $ = (id) => document.getElementById(id);
const INK = '#0e3b53';
const LANE = '#1d6a86';
const SHADE = 'rgba(29, 106, 134, 0.10)';
const MUTED = '#557685';
const GRID = '#e6f0f2';

let rec = null;      // {meta, samples, n, rate, duration, mag}
let t = 0;           // playhead, seconds
let playing = false;
let lastFrame = 0;
let overviewCache = null; // {width, min, max, lo, hi}

/* The window of samples the charts show, in the shape LivePanel reads from LiveStore. */
const view = {
  windowS: 10,
  rateHz: 104,
  index: [],
  rows: [],
  get newest() {
    return this.index.length ? this.index[this.index.length - 1] : null;
  },
};

const label = (s) => (t - s < -1e-6 ? '' : formatTime(t - s).replace(/\.\d$/, ''));
const panels = [
  new LivePanel($('r-accel-chart'), $('r-accel-legend'), view,
    { offset: 0, unit: 'm/s²', decimals: 2, minSpan: 4, emptyText: 'Press Play.', timeLabel: label }),
  new LivePanel($('r-gyro-chart'), $('r-gyro-legend'), view,
    { offset: 3, unit: 'rad/s', decimals: 2, minSpan: 1, emptyText: 'Press Play.', timeLabel: label }),
];

function showError(msg) {
  $('r-error').textContent = msg;
  $('r-error').hidden = !msg;
}

/* ---------- loading ---------- */

async function open(file) {
  showError('');
  let parsed;
  try {
    parsed = parseCsv(await file.text());
  } catch {
    showError(`${file.name} is not a recording saved by this page. Open a CSV from Download CSV.`);
    return;
  }
  const n = parsed.samples.length / 6;
  if (n === 0) {
    showError(`${file.name} has no samples.`);
    return;
  }
  const { meta } = parsed;
  const rate = meta.durationS > 0 ? n / meta.durationS : meta.rateHz;
  rec = { meta, samples: parsed.samples, n, rate, duration: n / rate, mag: magnitudes(parsed.samples) };
  overviewCache = null;
  view.rateHz = rate;
  t = 0;
  playing = false;

  $('r-title').textContent = file.name.replace(/\.csv$/i, '');
  $('r-summary').textContent =
    `${meta.board}${meta.label ? ` (${meta.label})` : ''}, ${meta.rateHz} Hz, ${n.toLocaleString('en-US')} samples, ${formatTime(rec.duration)}`;
  $('r-drop').hidden = true;
  $('r-player').hidden = false;
  $('r-overview').setAttribute('aria-valuemax', String(Math.round(rec.duration)));
  seek(0);
}

/* ---------- playback ---------- */

function seek(to) {
  if (!rec) return;
  t = Math.min(rec.duration, Math.max(0, to));
  if (t >= rec.duration) playing = false;
  render();
}

function setPlaying(on) {
  if (!rec) return;
  if (on && t >= rec.duration) t = 0; // play again from the start
  playing = on;
  lastFrame = performance.now();
  render();
  if (on) requestAnimationFrame(frame);
}

function frame(now) {
  if (!playing) return;
  const speed = Number($('r-speed').value);
  seek(t + ((now - lastFrame) / 1000) * speed);
  lastFrame = now;
  if (playing) requestAnimationFrame(frame);
}

function fillView() {
  view.windowS = Number($('r-window').value);
  const { start, end } = windowRange(t, view.windowS, rec.rate, rec.n);
  view.index = [];
  view.rows = [];
  for (let i = start; i < end; i++) {
    view.index.push(i);
    view.rows.push(rec.samples.subarray(i * 6, i * 6 + 6));
  }
}

function render() {
  if (!rec) return;
  fillView();
  panels.forEach((p) => p.draw());
  drawOverview();
  $('r-play').textContent = playing ? 'Pause' : t >= rec.duration ? 'Play again' : 'Play';
  const clock = $('r-clock');
  clock.textContent = `${formatTime(t)} `;
  const small = document.createElement('small');
  small.textContent = `/ ${formatTime(rec.duration)}`;
  clock.append(small);
  $('r-overview').setAttribute('aria-valuenow', String(Math.round(t)));
  $('r-overview').setAttribute('aria-valuetext', `${formatTime(t)} of ${formatTime(rec.duration)}`);
}

/* ---------- overview strip ---------- */

const OV_PAD = { l: 44, r: 30, t: 8, b: 20 };

function drawOverview() {
  const c = $('r-overview');
  const dpr = window.devicePixelRatio || 1;
  const w = c.clientWidth;
  const h = c.clientHeight;
  if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) {
    c.width = Math.round(w * dpr);
    c.height = Math.round(h * dpr);
  }
  const pw = w - OV_PAD.l - OV_PAD.r;
  const ph = h - OV_PAD.t - OV_PAD.b;
  if (!overviewCache || overviewCache.width !== pw) {
    const { min, max } = bucketMinMax(rec.mag, Math.max(1, Math.round(pw)));
    let hi = 0;
    for (const v of max) if (v > hi) hi = v;
    overviewCache = { width: pw, min, max, hi: Math.max(20, Math.ceil(hi / 10) * 10) };
  }
  const { min, max, hi } = overviewCache;
  const ctx = c.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  ctx.font = '12px "Avenir Next", Avenir, system-ui, sans-serif';
  const y = (v) => OV_PAD.t + ph - (v / hi) * ph;
  const x = (s) => OV_PAD.l + (s / rec.duration) * pw;

  // 1 g reference line and scale
  ctx.strokeStyle = GRID;
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(OV_PAD.l, Math.round(y(9.81)) + 0.5);
  ctx.lineTo(OV_PAD.l + pw, Math.round(y(9.81)) + 0.5);
  ctx.stroke();
  ctx.fillStyle = MUTED;
  ctx.textAlign = 'right';
  ctx.textBaseline = 'middle';
  ctx.fillText('1 g', OV_PAD.l - 8, y(9.81));
  ctx.fillText(String(hi), OV_PAD.l - 8, y(hi));

  // the chart window, shaded
  const ws = Number($('r-window').value);
  ctx.fillStyle = SHADE;
  ctx.fillRect(x(Math.max(0, t - ws)), OV_PAD.t, Math.max(1, x(t) - x(Math.max(0, t - ws))), ph);

  // |a| as one min-max column per pixel
  ctx.strokeStyle = LANE;
  ctx.beginPath();
  for (let i = 0; i < min.length; i++) {
    const xx = OV_PAD.l + i + 0.5;
    ctx.moveTo(xx, y(max[i]));
    ctx.lineTo(xx, Math.max(y(min[i]), y(max[i]) + 1));
  }
  ctx.stroke();

  // time ticks at start, middle, end
  ctx.fillStyle = MUTED;
  ctx.textBaseline = 'top';
  [[0, 'left'], [rec.duration / 2, 'center'], [rec.duration, 'right']].forEach(([s, align]) => {
    ctx.textAlign = align;
    ctx.fillText(formatTime(s).replace(/\.\d$/, ''), x(s), OV_PAD.t + ph + 4);
  });

  // playhead
  ctx.strokeStyle = INK;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(Math.round(x(t)), OV_PAD.t - 4);
  ctx.lineTo(Math.round(x(t)), OV_PAD.t + ph);
  ctx.stroke();
}

function seekToPointer(e) {
  const r = $('r-overview').getBoundingClientRect();
  const pw = r.width - OV_PAD.l - OV_PAD.r;
  seek(((e.clientX - r.left - OV_PAD.l) / pw) * rec.duration);
}

/* ---------- wiring ---------- */

$('r-file').addEventListener('change', (e) => {
  if (e.target.files[0]) open(e.target.files[0]);
  e.target.value = '';
});

/* A CSV dropped anywhere on the page opens in Replay. */
document.addEventListener('dragover', (e) => {
  e.preventDefault();
  if (current() !== 'replay') show('replay');
  document.body.classList.add('dragging');
});
document.addEventListener('dragleave', (e) => {
  if (e.relatedTarget === null) document.body.classList.remove('dragging');
});
document.addEventListener('drop', (e) => {
  e.preventDefault();
  document.body.classList.remove('dragging');
  const f = e.dataTransfer.files[0];
  if (f) {
    show('replay');
    open(f);
  }
});

$('r-play').addEventListener('click', () => setPlaying(!playing));
$('r-speed').addEventListener('change', () => { lastFrame = performance.now(); });
$('r-window').addEventListener('change', render);

const ov = $('r-overview');
ov.addEventListener('pointerdown', (e) => {
  if (!rec) return;
  ov.setPointerCapture(e.pointerId);
  seekToPointer(e);
});
ov.addEventListener('pointermove', (e) => {
  if (rec && ov.hasPointerCapture(e.pointerId)) seekToPointer(e);
});

document.addEventListener('keydown', (e) => {
  if (!rec || current() !== 'replay' || e.target.closest('select, input, a, [role=tab]')) return;
  if (e.key === ' ') {
    if (e.target.closest('button')) return; // the focused button handles Space itself
    e.preventDefault();
    setPlaying(!playing);
  } else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
    e.preventDefault();
    const step = e.shiftKey ? 10 : 1;
    seek(t + (e.key === 'ArrowLeft' ? -step : step));
  }
});

/* index.html#csv=<path>[&t=<seconds>] opens a CSV served next to the page in Replay, e.g. a saved
 * recording, optionally at a time. */
const fromHash = /^#csv=([^&]+)(?:&t=(\d+(?:\.\d+)?))?$/.exec(location.hash);
if (fromHash) {
  const path = decodeURIComponent(fromHash[1]);
  fetch(path)
    .then((r) => (r.ok ? r.blob() : Promise.reject(new Error(r.statusText))))
    .then((b) => open(new File([b], path.split('/').pop())))
    .then(() => fromHash[2] && seek(Number(fromHash[2])))
    .catch((err) => showError(`Could not open ${path}: ${err.message}`));
}

window.addEventListener('tabshow', (e) => {
  if (e.detail === 'replay') {
    overviewCache = null;
    render();
  } else if (playing) {
    setPlaying(false); // nobody is watching
  }
});

window.addEventListener('resize', () => {
  overviewCache = null;
  render();
});
