// A saved report's temperature readings (`report temps N`) and the water temperature worked out
// from them. The app's rec/TempReadings.kt gives the same; the shared cases are "reportTemps" and
// "waterTemp" in test/protocol-cases.json.
import { parseReportReply, parseReportTempsLine } from './protocol.js';

/* Only the board's (IMU) readings taken in a length, this long after the first length started,
 * count: until then the board is still settling to the water. */
export const WATER_SETTLE_S = 300;
export const WATER_MIN_READINGS = 3;
/* Added to the median; to be set after a swim in water of a known temperature. */
export const WATER_OFFSET_C = 0.0;

const tenths = (x) => Math.round(x * 10); // the board's values have one decimal

/** A temperature with one decimal; one that rounds to minus zero is "0.0". */
export function oneDecimal(c) {
  const text = c.toFixed(1);
  return text === '-0.0' ? '0.0' : text;
}

/** The readings [{t, imu, chip}] of the `report temps` reply lines; null when the board gave an
 *  error (also after some readings, or for firmware without the command), or the reply is not
 *  whole. */
export function collectReportTemps(lines) {
  const readings = [];
  for (const line of lines) {
    if (parseReportReply(line)?.kind === 'error') return null;
    const got = parseReportTempsLine(line);
    if (got?.kind === 'end') return got.count === readings.length ? readings : null;
    if (got) readings.push({ t: got.t, imu: got.imu, chip: got.chip });
  }
  return null;
}

/** The estimated water temperature in °C, one decimal, from the readings and the report's lengths
 *  ({start, secs}, on the readings' time base); null with too few readings to tell. */
export function waterTemp(readings, lengths) {
  if (!readings || !lengths.length) return null;
  const settled = tenths(lengths[0].start) + WATER_SETTLE_S * 10;
  const inLength = (t) => lengths.some((l) => t >= tenths(l.start) && t <= tenths(l.start) + tenths(l.secs));
  const water = readings
    .filter((r) => r.imu !== null && tenths(r.t) >= settled && inLength(tenths(r.t)))
    .map((r) => tenths(r.imu))
    .sort((a, b) => a - b);
  if (water.length < WATER_MIN_READINGS) return null;
  const median = (water[(water.length - 1) >> 1] + water[water.length >> 1]) / 2;
  return Math.round(median + WATER_OFFSET_C * 10) / 10;
}
