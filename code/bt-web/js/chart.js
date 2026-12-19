// Live sensor chart: the last few seconds of samples, newest at the right, drawn on a canvas.
// One LiveStore feeds two LivePanels (acceleration and gyro), so both scroll together.

/** Series colours for x, y, z (validated for colour-blind separation on white; contrast is
 *  below 3:1 for two of them, so every line also carries a direct label and a text legend). */
export const AXIS_COLORS = ['#257de0', '#f47230', '#00b894'];
const AXES = ['x', 'y', 'z'];
const INK = '#0e3b53';
const MUTED = '#557685';
const GRID = '#e6f0f2';
const ZERO = '#b9d6db';

export class LiveStore {
  constructor(windowS = 10) {
    this.windowS = windowS;
    this.reset(104);
  }

  reset(rateHz) {
    this.rateHz = rateHz || 104;
    this.index = []; // sample index of each row
    this.rows = []; // Float32Array(6) per sample
  }

  /** Adds `count` samples starting at sample index `first`; drops anything older than the
   *  window. samples is a Float32Array of 6-value rows. */
  push(first, samples) {
    const n = samples.length / 6;
    const last = this.index.length ? this.index[this.index.length - 1] : -1;
    for (let k = 0; k < n; k++) {
      const i = first + k;
      if (i <= last) continue; // already have it
      this.index.push(i);
      this.rows.push(samples.slice(k * 6, k * 6 + 6));
    }
    const keep = Math.ceil(this.windowS * this.rateHz) + 1;
    if (this.index.length > keep) {
      this.index.splice(0, this.index.length - keep);
      this.rows.splice(0, this.rows.length - keep);
    }
  }

  get newest() {
    return this.index.length ? this.index[this.index.length - 1] : null;
  }
}

function niceStep(span, ticks) {
  const raw = span / ticks;
  const mag = 10 ** Math.floor(Math.log10(raw));
  const f = raw / mag;
  return (f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10) * mag;
}

export class LivePanel {
  /** offset 0 = accel columns, 3 = gyro. legend: element that gets the current values.
   *  timeLabel(s) names the time s seconds before the right edge (default: "now", "−5 s"). */
  constructor(canvas, legend, store, { offset, unit, decimals, minSpan, emptyText, timeLabel }) {
    this.canvas = canvas;
    this.legend = legend;
    this.store = store;
    this.offset = offset;
    this.unit = unit;
    this.decimals = decimals;
    this.minSpan = minSpan;
    this.emptyText = emptyText;
    this.timeLabel = timeLabel ?? ((s) => (s === 0 ? 'now' : `−${s} s`));
    this.buildLegend();
  }

  buildLegend() {
    this.values = AXES.map((a, k) => {
      const item = document.createElement('span');
      item.className = 'key';
      const sw = document.createElement('i');
      sw.style.background = AXIS_COLORS[k];
      const name = document.createElement('span');
      name.textContent = a;
      const val = document.createElement('b');
      val.textContent = '–';
      item.append(sw, name, val);
      this.legend.append(item);
      return val;
    });
  }

  draw() {
    const { canvas, store } = this;
    const dpr = window.devicePixelRatio || 1;
    const w = canvas.clientWidth;
    const h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }
    const ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    ctx.font = '12px "Avenir Next", Avenir, system-ui, sans-serif';

    const pad = { l: 44, r: 30, t: 10, b: 22 };
    const pw = w - pad.l - pad.r;
    const ph = h - pad.t - pad.b;
    const n = store.index.length;
    const newest = store.newest;

    // y range over the window, always including 0
    let lo = 0;
    let hi = 0;
    for (const r of store.rows) {
      for (let k = 0; k < 3; k++) {
        const v = r[this.offset + k];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
      }
    }
    if (hi - lo < this.minSpan) {
      const mid = (hi + lo) / 2;
      lo = Math.min(lo, mid - this.minSpan / 2);
      hi = Math.max(hi, mid + this.minSpan / 2);
    }
    const step = niceStep(hi - lo, 4);
    lo = Math.floor(lo / step) * step;
    hi = Math.ceil(hi / step) * step;
    const y = (v) => pad.t + ph - ((v - lo) / (hi - lo)) * ph;
    const x = (i) => pad.l + pw + ((i - newest) / store.rateHz / store.windowS) * pw;

    // grid and y ticks
    ctx.lineWidth = 1;
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let v = lo; v <= hi + step / 2; v += step) {
      const yy = Math.round(y(v)) + 0.5;
      ctx.strokeStyle = Math.abs(v) < step / 2 ? ZERO : GRID;
      ctx.beginPath();
      ctx.moveTo(pad.l, yy);
      ctx.lineTo(pad.l + pw, yy);
      ctx.stroke();
      ctx.fillStyle = MUTED;
      ctx.fillText(Number(v.toFixed(6)).toString(), pad.l - 8, yy);
    }
    // time ticks
    ctx.textBaseline = 'top';
    for (let s = 0; s <= store.windowS; s += store.windowS / 2) {
      const xx = pad.l + pw - (s / store.windowS) * pw;
      ctx.textAlign = s === 0 ? 'right' : s === store.windowS ? 'left' : 'center';
      ctx.fillStyle = MUTED;
      ctx.fillText(this.timeLabel(s), xx, pad.t + ph + 6);
    }

    if (n === 0) {
      ctx.fillStyle = MUTED;
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.font = '14px "Avenir Next", Avenir, system-ui, sans-serif';
      ctx.fillText(this.emptyText, pad.l + pw / 2, pad.t + ph / 2 - 12);
      this.values.forEach((el) => { el.textContent = '–'; });
      return;
    }

    // lines: a gap of more than half a second breaks the line
    const maxGap = Math.max(2, store.rateHz / 2);
    ctx.save();
    ctx.beginPath();
    ctx.rect(pad.l, pad.t - 2, pw, ph + 4);
    ctx.clip();
    ctx.lineWidth = 2;
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    for (let k = 0; k < 3; k++) {
      ctx.strokeStyle = AXIS_COLORS[k];
      ctx.beginPath();
      for (let j = 0; j < n; j++) {
        const xx = x(store.index[j]);
        const yy = y(store.rows[j][this.offset + k]);
        if (j === 0 || store.index[j] - store.index[j - 1] > maxGap) ctx.moveTo(xx, yy);
        else ctx.lineTo(xx, yy);
      }
      ctx.stroke();
    }
    ctx.restore();

    // direct labels at the line ends, nudged apart so they never overlap
    const last = store.rows[n - 1];
    const ends = [0, 1, 2]
      .map((k) => ({ k, y: y(last[this.offset + k]) }))
      .sort((a, b) => a.y - b.y);
    for (let j = 1; j < ends.length; j++) {
      if (ends[j].y - ends[j - 1].y < 13) ends[j].y = ends[j - 1].y + 13;
    }
    ctx.textAlign = 'left';
    ctx.textBaseline = 'middle';
    for (const e of ends) {
      ctx.fillStyle = AXIS_COLORS[e.k];
      ctx.beginPath();
      ctx.arc(pad.l + pw + 6, e.y, 3, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillStyle = INK;
      ctx.fillText(AXES[e.k], pad.l + pw + 13, e.y);
    }

    this.values.forEach((el, k) => {
      el.textContent = `${last[this.offset + k].toFixed(this.decimals)} ${this.unit}`;
    });
  }
}
