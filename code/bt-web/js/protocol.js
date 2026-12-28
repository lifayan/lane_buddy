// The board's `rec` shell protocol: status lines, checked data lines, and the 12-byte samples.
// Formats are defined in firmware/recording/bringup/src/logic/rec_format.c.

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

/** CRC-32 (IEEE, as zlib.crc32) of a Uint8Array, as an unsigned number. */
export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

function fromBase64(s) {
  const bin = atob(s);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

/* "rec <tag> <number> <base64> <crc32>" → {at, bytes}, null for another line; throws on a bad CRC. */
function parseChecked(tag, line) {
  const m = new RegExp(`rec ${tag} (\\d+) ([A-Za-z0-9+/=]*) ([0-9a-f]{8})$`).exec(line.trim());
  if (!m) return null;
  const at = Number(m[1]);
  const bytes = fromBase64(m[2]);
  if (crc32(bytes) !== parseInt(m[3], 16)) throw new Error(`CRC mismatch in line at ${at}`);
  return { at, bytes };
}

/** {offset, bytes} for a `rec data <offset> <base64> <crc32>` line, null for any other line.
 *  Throws when the CRC does not match. */
export function parseDataLine(line) {
  const r = parseChecked('data', line);
  return r && r.bytes.length > 0 ? { offset: r.at, bytes: r.bytes } : null;
}

/** {first, count, samples} for a `rec live <first> <base64> <crc32>` line (the newest samples
 *  while recording; samples as decodeSamples gives them), null for any other line. Throws when
 *  the CRC does not match. */
export function parseLiveLine(line) {
  const r = parseChecked('live', line);
  if (!r) return null;
  const samples = decodeSamples(r.bytes);
  return { first: r.at, count: samples.length / 6, samples };
}

const STATUS_HEAD = /rec: (idle|recording|stored \(incomplete\)|stored), (\d+) samples(.*)$/;

/** The `rec info` status line as an object, or null for any other line. Each field after the
 *  sample count is read on its own, so a field this page does not know is skipped rather than
 *  making the whole line unreadable. */
export function parseStatus(line) {
  const m = STATUS_HEAD.exec(line.trim());
  if (!m) return null;
  // ", link ..." is always last and has commas of its own
  const linkAt = m[3].indexOf(', link ');
  const link = linkAt >= 0 ? m[3].slice(linkAt + 7) : null;
  const fields = (linkAt >= 0 ? m[3].slice(0, linkAt) : m[3]).split(', ').filter(Boolean);
  const get = (re) => {
    for (const f of fields) {
      const r = re.exec(f);
      if (r) return r[1];
    }
    return null;
  };
  const rate = get(/^(\d+) Hz$/);
  const seconds = get(/^(\d+(?:\.\d+)?) s$/);
  const max = get(/^max (\d+) samples$/);
  const dropped = get(/^dropped (\d+)$/);
  return {
    state: m[1] === 'stored (incomplete)' ? 'incomplete' : m[1],
    samples: Number(m[2]),
    rateHz: rate !== null ? Number(rate) : null,
    seconds: seconds !== null ? Number(seconds) : null,
    maxSamples: max !== null ? Number(max) : null,
    downloaded: get(/^downloaded (yes|no)$/) === 'yes',
    dropped: dropped !== null ? Number(dropped) : 0,
    link,
  };
}

/** `rec: error, <reason>` → reason, else null. */
export function parseError(line) {
  const m = /rec: error, (.*)$/.exec(line.trim());
  return m ? m[1] : null;
}

export const SAMPLE_SIZE = 12;

/** Samples as a Float32Array of rows [ax, ay, az (m/s²), gx, gy, gz (rad/s)]. */
export function decodeSamples(bytes) {
  const n = Math.floor(bytes.length / SAMPLE_SIZE);
  const v = new DataView(bytes.buffer, bytes.byteOffset, n * SAMPLE_SIZE);
  const out = new Float32Array(n * 6);
  for (let i = 0; i < n; i++) {
    for (let k = 0; k < 6; k++) {
      const raw = v.getInt16(i * SAMPLE_SIZE + 2 * k, true);
      out[i * 6 + k] = k < 3 ? raw / 100 : raw / 1000;
    }
  }
  return out;
}

/** The battery check's report line ("[PASS] battery  4.10 V") as {volts, ok, note}, volts
 *  null when the board could not measure; null for any other line. */
export function parseBattery(line) {
  const m = /\[(PASS|FAIL|SKIP|WAIT)\] battery\s+(.*)$/.exec(line.trim());
  if (!m) return null;
  const v = /^(\d+(?:\.\d+)?) V(?:, (.*))?$/.exec(m[2]);
  return {
    volts: v ? Number(v[1]) : null,
    ok: m[1] === 'PASS',
    note: v ? v[2] ?? '' : m[2],
  };
}

/* The swim report's lines, formatted in firmware/reporting/src/swim_report.c. */
const SWIM_POSITION = /^swim position (wrist|head|\?)$/;
const SWIM_POOL = /^swim pool (?:unset|(\d+(?:\.\d)?) m)$/;
const SWIM_LEN = /^swim len (\d+): set (\d+), (\d+\.\d) s, (\d+\.\d) s, (\d+) strokes, (full|part), stops (\d+), stroke (freestyle|backstroke|\?)(?:, breaths (\d+))?(?:, (\d+(?:\.\d)?) m)?$/;
const SWIM_END = /^swim end (\d+) lengths, (\d+) full, (?:(\d+(?:\.\d)?) m, )?dropped (\d+)(, truncated)?$/;
const SWIM_REST = /^swim rest (\d+(?:\.\d)?) s$/;
const optional = (s) => (s === undefined ? null : Number(s));

/** {seconds} for the reply to `swim rest` ("swim rest 15 s"), null for any other line. */
export function parseSwimRest(line) {
  const m = SWIM_REST.exec(line);
  return m ? { seconds: Number(m[1]) } : null;
}

/** One line of `swim report` or the reply to `swim pool`, by kind: 'position', 'pool', 'len' or
 *  'end'. null for any other line. What the board leaves out (pool, breaths, metres) is null. */
export function parseSwimLine(line) {
  let m = SWIM_POSITION.exec(line);
  if (m) return { kind: 'position', position: m[1] };
  m = SWIM_POOL.exec(line);
  if (m) return { kind: 'pool', metres: optional(m[1]) };
  m = SWIM_LEN.exec(line);
  if (m) {
    return {
      kind: 'len', n: Number(m[1]), set: Number(m[2]), start: Number(m[3]), secs: Number(m[4]),
      strokes: Number(m[5]), full: m[6] === 'full', stops: Number(m[7]), stroke: m[8],
      breaths: optional(m[9]), metres: optional(m[10]),
    };
  }
  m = SWIM_END.exec(line);
  if (m) {
    return {
      kind: 'end', lengths: Number(m[1]), full: Number(m[2]), metres: optional(m[3]),
      dropped: Number(m[4]), truncated: m[5] !== undefined,
    };
  }
  return null;
}

/* The board's `label` command (firmware/recording/bringup/src/label.c). */
export const LABEL_MAX_BYTES = 40;

/** {label} for a `label: <text>` reply line, label null for `label: none`; null for any other
 *  line, including an error and the reply of firmware without the command. */
export function parseLabel(line) {
  const m = /^label: (.+)$/.exec(line);
  if (!m || m[1].startsWith('error, ') || m[1] === 'command not found') return null;
  return { label: m[1] === 'none' ? null : m[1] };
}

/** `label: error, <reason>` → reason, else null. */
export function parseLabelError(line) {
  const m = /^label: error, (.*)$/.exec(line);
  return m ? m[1] : null;
}

/** The command that stores this label (or clears it, for blank text), null when it is more than
 *  the board takes. The board's shell drops bytes >= 0x80 and eats quotes, backslashes and
 *  wildcards, so those go as its own \xHH escapes inside quotes (':' too, so the echo never
 *  reads as a reply). */
export function labelCommand(text) {
  const bytes = new TextEncoder().encode(text.trim());
  if (bytes.length === 0) return 'label clear';
  if (bytes.length > LABEL_MAX_BYTES) return null;
  let out = '';
  for (const b of bytes) {
    const c = String.fromCharCode(b);
    out += /[A-Za-z0-9 _.,()+=\/-]/.test(c) ? c : `\\x${b.toString(16).padStart(2, '0')}`;
  }
  return `label set "${out.startsWith('-') ? ' ' : ''}${out}"`; // "-h" alone would ask for help
}
