// The board's shell over Web Bluetooth (Nordic UART Service), one command at a time.

const NUS = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
const NUS_RX = '6e400002-b5a3-f393-e0a9-e50e24dcca9e'; // page -> board (write)
const NUS_TX = '6e400003-b5a3-f393-e0a9-e50e24dcca9e'; // board -> page (notify)
const CHUNK = 20; // fits the smallest ATT MTU; commands are short
const ANSI = /\x1b\[[0-9;]*[A-Za-z]/g;
const PROMPT = /^\w+:~\$ ?/;

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** True for a one-line `rec ...` reply ("rec: <status>" or "rec: error, ..."). */
export const isRecReply = (line) => /rec: /.test(line);

/** A shell line without terminal escapes. The board's echo of a command comes back after its
 *  prompt; it is returned as "$ <command>" so it never parses as a reply. */
export function cleanLine(raw) {
  const s = raw.replace(ANSI, '').replace(/\r/g, '').trimEnd();
  return PROMPT.test(s) ? `$ ${s.replace(PROMPT, '')}` : s;
}

export class BoardLink {
  /** Shows Chrome's device picker; resolves to an unconnected link. */
  static async request() {
    const device = await navigator.bluetooth.requestDevice({
      filters: [{ namePrefix: 'XIAO-' }, { namePrefix: 'SWIM-' }],
      optionalServices: [NUS],
    });
    return new BoardLink(device);
  }

  constructor(device) {
    this.device = device;
    this.decoder = new TextDecoder();
    this.buf = '';
    this.lineCbs = [];
    this.disconnectCbs = [];
    this.waiter = null;
    this.queue = Promise.resolve();
    device.addEventListener('gattserverdisconnected', () => this._disconnected());
  }

  get name() {
    return this.device.name ?? 'board';
  }

  get connected() {
    return this.device.gatt.connected;
  }

  async connect() {
    const server = await this.device.gatt.connect();
    const service = await server.getPrimaryService(NUS);
    this.rx = await service.getCharacteristic(NUS_RX);
    this.tx = await service.getCharacteristic(NUS_TX);
    this.tx.addEventListener('characteristicvaluechanged', (e) => this._data(e.target.value));
    await this.tx.startNotifications();
    await sleep(500); // the board enables its shell once notifications are on
  }

  disconnect() {
    if (this.connected) this.device.gatt.disconnect();
  }

  onLine(cb) {
    this.lineCbs.push(cb);
  }

  onDisconnect(cb) {
    this.disconnectCbs.push(cb);
  }

  /** Sends text and resolves to the reply lines up to the one isDone accepts. Rejects when no
   *  line arrives for quietMs, or on disconnect. quietMs may be a function of the lines so far.
   *  Commands run one after another. */
  command(text, isDone = isRecReply, quietMs = 5000) {
    const run = () =>
      new Promise((resolve, reject) => {
        if (!this.connected) {
          reject(new Error('not connected'));
          return;
        }
        const w = { lines: [], timer: 0 };
        const finish = (err) => {
          clearTimeout(w.timer);
          if (this.waiter === w) this.waiter = null;
          if (err) reject(err);
          else resolve(w.lines);
        };
        const arm = () => {
          clearTimeout(w.timer);
          const quiet = typeof quietMs === 'function' ? quietMs(w.lines) : quietMs;
          w.timer = setTimeout(() => finish(new Error(`no reply to '${text}'`)), quiet);
        };
        w.push = (line) => {
          w.lines.push(line);
          if (isDone(line)) finish();
          else arm();
        };
        w.fail = finish;
        this.waiter = w;
        arm();
        this._write(`${text}\r\n`).catch(finish);
      });
    const p = this.queue.then(run, run);
    this.queue = p.catch(() => {});
    return p;
  }

  /** Sends text without waiting for a reply (output still reaches onLine), after any queued
   *  command. */
  send(text) {
    const p = this.queue.then(() => this._write(`${text}\r\n`));
    this.queue = p.catch(() => {});
    return p;
  }

  async _write(text) {
    const bytes = new TextEncoder().encode(text);
    for (let i = 0; i < bytes.length; i += CHUNK) {
      const piece = bytes.slice(i, i + CHUNK);
      if (this.rx.writeValueWithoutResponse) await this.rx.writeValueWithoutResponse(piece);
      else await this.rx.writeValue(piece);
    }
  }

  _data(view) {
    this.buf += this.decoder.decode(view, { stream: true });
    let i;
    while ((i = this.buf.indexOf('\n')) >= 0) {
      const line = cleanLine(this.buf.slice(0, i));
      this.buf = this.buf.slice(i + 1);
      if (line === '' || line === '$ ') continue;
      for (const cb of this.lineCbs) cb(line);
      this.waiter?.push(line);
    }
  }

  _disconnected() {
    this.buf = '';
    this.waiter?.fail(new Error('disconnected'));
    for (const cb of this.disconnectCbs) cb();
  }
}
