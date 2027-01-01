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
  const free = get(/^free (\d+) of \d+ blocks$/);
  return {
    state: m[1] === 'stored (incomplete)' ? 'incomplete' : m[1],
    samples: Number(m[2]),
    rateHz: rate !== null ? Number(rate) : null,
    seconds: seconds !== null ? Number(seconds) : null,
    maxSamples: max !== null ? Number(max) : null,
    downloaded: get(/^downloaded (yes|no)$/) === 'yes',
    dropped: dropped !== null ? Number(dropped) : 0,
    damaged: fields.includes('damaged'), // nothing to download, only Delete (erase) helps
    free: free !== null ? Number(free) : null, // free and reusable blocks; null on older firmware
    link,
  };
}

const REC_ITEM = /^rec item (\d+): (recording|stored \(incomplete\)|stored), (\d+) samples, (\d+) Hz, (\d+(?:\.\d+)?) s, downloaded (yes|no), blocks (\d+)$/;
const REC_LIST_END = /^rec list end (\d+), free (\d+) of \d+ blocks$/;

/** A line of `rec list`, by kind: 'item' {number, state ('stored', 'incomplete' or
 *  'recording'), samples, rateHz, seconds, downloaded, blocks}, or 'end' {count, free} with free
 *  the free and reusable blocks. null for any other line. */
export function parseRecListLine(line) {
  const t = line.trim();
  let m = REC_ITEM.exec(t);
  if (m) {
    return {
      kind: 'item', number: Number(m[1]), state: m[2] === 'stored (incomplete)' ? 'incomplete' : m[2],
      samples: Number(m[3]), rateHz: Number(m[4]), seconds: Number(m[5]), downloaded: m[6] === 'yes',
      blocks: Number(m[7]),
    };
  }
  m = REC_LIST_END.exec(t);
  return m ? { kind: 'end', count: Number(m[1]), free: Number(m[2]) } : null;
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

/* The board's `version` command (firmware/recording/bringup/src/version_shell.c). */

/** {major, minor, patch} for a `version <major>.<minor>.<patch>` line, null for any other line,
 *  including the reply of firmware without the command. */
export function parseVersion(line) {
  const m = /^version (\d+)\.(\d+)\.(\d+)$/.exec(line);
  return m ? { major: Number(m[1]), minor: Number(m[2]), patch: Number(m[3]) } : null;
}

/** What a board's details say for a reply line to `version`; null for a line that is not one. */
export function firmwareText(line) {
  if (line === 'version: command not found') return 'Firmware older than 0.0.1';
  const v = parseVersion(line);
  return v && `Firmware ${v.major}.${v.minor}.${v.patch}`;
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

/* The clock, temp and report commands. Report lines are formatted in
 * firmware/recording/bringup/src/logic/report_lines.c, the others in logic/clock_temp_fmt.c. */

/** {unix} (null when unset) or {error} for the reply to `clock`, null for any other line. */
export function parseClockLine(line) {
  const m = /^clock (\d+|unset)$/.exec(line);
  if (m) return { unix: m[1] === 'unset' ? null : Number(m[1]) };
  const e = /^clock: (?:error, (.*)|(command not found))$/.exec(line);
  return e ? { error: e[1] ?? e[2] } : null;
}

const DEG = '(-?\\d+\\.\\d|\\?)';
const degrees = (s) => (s === '?' ? null : Number(s));
const TEMP = new RegExp(`^temp imu ${DEG} C, chip ${DEG} C$`);
const SENSOR = `${DEG} C \\(start ${DEG}, end ${DEG}\\)`;
const REPORT_TEMP = new RegExp(`^report temp imu ${SENSOR}, chip ${SENSOR}$`);

/** {imu, chip} in °C (null for a sensor that failed) for the `temp` reply, else null. */
export function parseTempLine(line) {
  const m = TEMP.exec(line);
  return m ? { imu: degrees(m[1]), chip: degrees(m[2]) } : null;
}

const REPORT = /^report (\d+): (time unknown|\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ), (complete|incomplete|in progress), (\d+) lengths, (?:pool unset|(\d+(?:\.\d)?) m)$/;
const REPORT_END = /^report end (\d+) reports, (?:(\d+) free|full)$/;

/** A line of `report list` (also the first of `report show`), by kind: 'report' (time null when
 *  the board had no clock, metres null without a pool) or 'end'. null for any other line. */
export function parseReportListLine(line) {
  let m = REPORT.exec(line);
  if (m) {
    return {
      kind: 'report', number: Number(m[1]), time: m[2] === 'time unknown' ? null : m[2],
      status: m[3], lengths: Number(m[4]), metres: m[5] === undefined ? null : Number(m[5]),
    };
  }
  m = REPORT_END.exec(line);
  if (!m) return null;
  return { kind: 'end', count: Number(m[1]), free: Number(m[2] ?? 0), full: m[2] === undefined };
}

/** {imu, chip}, each {median, start, end} or null when nothing was read, for the temperature
 *  line of `report show`; null for any other line. */
export function parseReportTempLine(line) {
  if (line === 'report temp none') return { imu: null, chip: null };
  const m = REPORT_TEMP.exec(line);
  if (!m) return null;
  const sensor = (at) => (m[at] === '?' ? null
    : { median: degrees(m[at]), start: degrees(m[at + 1]), end: degrees(m[at + 2]) });
  return { imu: sensor(1), chip: sensor(4) };
}

const READING = new RegExp(`^report temp (\\d+): (\\d+\\.\\d) s, imu ${DEG} C, chip ${DEG} C$`);
const TEMPS_END = /^report temps end (\d+)$/;

/** A line of `report temps`, by kind: 'reading' (t in seconds from the recording's start, imu and
 *  chip null for a failed sensor) or 'end'. null for any other line, an error among them. */
export function parseReportTempsLine(line) {
  let m = READING.exec(line);
  if (m) return { kind: 'reading', n: Number(m[1]), t: Number(m[2]), imu: degrees(m[3]), chip: degrees(m[4]) };
  m = TEMPS_END.exec(line);
  return m ? { kind: 'end', count: Number(m[1]) } : null;
}

/** The reply to `report delete` or `report pool`, or any report error, by kind: 'deleted',
 *  'deletedAll', 'pool' or 'error'. null for any other line. */
export function parseReportReply(line) {
  if (line === 'report deleted all') return { kind: 'deletedAll' };
  let m = /^report (\d+) deleted$/.exec(line);
  if (m) return { kind: 'deleted', number: Number(m[1]) };
  m = /^report (\d+) pool (?:unset|(\d+(?:\.\d)?) m)$/.exec(line);
  if (m) return { kind: 'pool', number: Number(m[1]), metres: m[2] === undefined ? null : Number(m[2]) };
  m = /^report: (?:error, (.*)|(command not found))$/.exec(line);
  return m ? { kind: 'error', reason: m[1] ?? m[2] } : null;
}

/** The line `swim report` adds about saving the swim, as {state: 'saving' | 'full' | 'error',
 *  number}; null for any other line. */
export function parseSwimSaving(line) {
  const m = /^swim (?:saving report (\d+)|not saved, report storage (full|error))$/.exec(line);
  if (!m) return null;
  return m[1] !== undefined ? { state: 'saving', number: Number(m[1]) } : { state: m[2], number: null };
}
