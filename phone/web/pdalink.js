// pdalink.js — the PDA Link protocol (docs/link.md) for a web page or Node.
//
// Messages, packets and a client that works over any transport with
//   send(Uint8Array message) -> Promise<Uint8Array response>
// webBluetoothTransport() is the real one (Chrome, Web Bluetooth); the tests use a TCP
// transport to the simulator (tests/web/link_test.mjs). The future Android app follows
// the same document.

export const SERVICE = "7d1b0010-5c3e-4a8f-9b2e-6f1d8a3c4e50";
export const REQUEST = "7d1b0011-5c3e-4a8f-9b2e-6f1d8a3c4e50";
export const RESPONSE = "7d1b0012-5c3e-4a8f-9b2e-6f1d8a3c4e50";
export const BEAM_SERVICE = "7d1b0001-5c3e-4a8f-9b2e-6f1d8a3c4e50"; // what PDAs advertise
export const MAX_MESSAGE = 8192;

const PKT_START = 1, PKT_DATA = 2, PKT_END = 3;
const enc = new TextEncoder(), dec = new TextDecoder();

// ---- CRC-32 (IEEE, as zlib) ----

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

export function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

// ---- Messages ----

// Builds a request: headers is an object (values become strings), body a string or bytes.
export function buildMessage(headers, body) {
  let head = "PDA-LINK 1\n";
  for (const [k, v] of Object.entries(headers)) {
    if (v === undefined || v === null) continue;
    head += `${k}: ${String(v).replace(/[\r\n]+/g, " ")}\n`;
  }
  const b = body === undefined || body === null ? null
          : typeof body === "string" ? enc.encode(body) : body;
  if (b) head += `length: ${b.length}\n`;
  head += "\n";
  const h = enc.encode(head);
  const out = new Uint8Array(h.length + (b ? b.length : 0));
  out.set(h);
  if (b) out.set(b, h.length);
  if (out.length > MAX_MESSAGE) throw new LinkError("too-big", "message over 8 KB");
  return out;
}

// Parses a message into {version, headers, body (Uint8Array), text (body as a string)}.
export function parseMessage(bytes) {
  // Headers are ASCII up to the blank line; find it in the bytes, not in decoded text.
  let end = -1;
  for (let i = 0; i + 1 < bytes.length; i++) {
    if (bytes[i] === 10 && bytes[i + 1] === 10) { end = i; break; }
    if (bytes[i] === 10 && bytes[i + 1] === 13 && bytes[i + 2] === 10) { end = i; break; }
  }
  if (end < 0) throw new LinkError("bad-response", "no blank line");
  const lines = dec.decode(bytes.subarray(0, end)).split("\n").map(l => l.replace(/\r$/, ""));
  const m = /^PDA-LINK (\d+)$/.exec(lines[0]);
  if (!m) throw new LinkError("bad-response", "not a PDA-LINK message");
  const headers = {};
  for (const l of lines.slice(1)) {
    const i = l.indexOf(":");
    if (i > 0) headers[l.slice(0, i)] = l.slice(i + 1).trim();
  }
  const start = end + (bytes[end + 1] === 13 ? 3 : 2);
  const len = headers.length ? parseInt(headers.length, 10) : 0;
  const body = bytes.subarray(start, start + len);
  if (body.length !== len) throw new LinkError("bad-response", "body length");
  return { version: parseInt(m[1], 10), headers, body, text: dec.decode(body) };
}

export class LinkError extends Error {
  constructor(code, message) {
    super(message ? `${code}: ${message}` : code);
    this.code = code;
  }
}

// ---- Packets ----

// Cuts a message into GATT packets with at most `room` bytes of data each (MTU - 3 - 1).
export function toPackets(message, room = 19) {
  const out = [];
  const start = new Uint8Array(5);
  start[0] = PKT_START;
  new DataView(start.buffer).setUint32(1, message.length, true);
  out.push(start);
  for (let i = 0; i < message.length; i += room) {
    const chunk = message.subarray(i, i + room);
    const p = new Uint8Array(chunk.length + 1);
    p[0] = PKT_DATA;
    p.set(chunk, 1);
    out.push(p);
  }
  const endp = new Uint8Array(5);
  endp[0] = PKT_END;
  new DataView(endp.buffer).setUint32(1, crc32(message), true);
  out.push(endp);
  return out;
}

// Puts packets back together: feed() each one; it returns the message when complete.
export class Reassembler {
  constructor() { this.buf = null; }
  feed(p) {
    const v = new DataView(p.buffer, p.byteOffset, p.byteLength);
    if (p[0] === PKT_START && p.length >= 5) {
      const len = v.getUint32(1, true);
      if (len === 0 || len > MAX_MESSAGE) throw new LinkError("bad-response", "length");
      this.buf = new Uint8Array(len);
      this.got = 0;
    } else if (p[0] === PKT_DATA && this.buf) {
      if (this.got + p.length - 1 > this.buf.length) throw new LinkError("bad-response", "too long");
      this.buf.set(p.subarray(1), this.got);
      this.got += p.length - 1;
    } else if (p[0] === PKT_END && this.buf && p.length >= 5) {
      const msg = this.buf;
      this.buf = null;
      if (this.got !== msg.length || crc32(msg) !== v.getUint32(1, true))
        throw new LinkError("bad-response", "damaged");
      return msg;
    } else {
      throw new LinkError("bad-response", "unexpected packet");
    }
    return null;
  }
}

// ---- Web Bluetooth transport ----

// Asks the user to pick a Pico PDA, connects, and returns a transport. The first request
// makes Chrome pair (the PDA must be in Settings > Bluetooth > Pair Phone the first time).
export async function webBluetoothTransport({ onDisconnect } = {}) {
  const device = await navigator.bluetooth.requestDevice({
    filters: [{ services: [BEAM_SERVICE] }],
    optionalServices: [SERVICE],
  });
  if (onDisconnect) device.addEventListener("gattserverdisconnected", onDisconnect);
  const server = await device.gatt.connect();
  const svc = await server.getPrimaryService(SERVICE);
  const req = await svc.getCharacteristic(REQUEST);
  const rsp = await svc.getCharacteristic(RESPONSE);
  const asm = new Reassembler();
  let pending = null;
  rsp.addEventListener("characteristicvaluechanged", e => {
    const v = e.target.value;
    const p = new Uint8Array(v.buffer, v.byteOffset, v.byteLength);
    try {
      const msg = asm.feed(p);
      if (msg && pending) { pending.resolve(msg); pending = null; }
    } catch (err) {
      if (pending) { pending.reject(err); pending = null; }
    }
  });
  await rsp.startNotifications(); // pairs here the first time (authenticated attribute)
  // Chrome does not expose the MTU; 20 bytes per write always fits (the minimum MTU 23).
  const room = 19;
  return {
    name: device.name,
    async send(message) {
      if (pending) throw new LinkError("busy", "one request at a time");
      const answer = new Promise((resolve, reject) => {
        pending = { resolve, reject };
        setTimeout(() => {
          if (pending) { pending = null; reject(new LinkError("timeout")); }
        }, 15000);
      });
      try {
        for (const p of toPackets(message, room)) await writeRetrying(req, p);
      } catch (err) {
        pending = null;
        throw err;
      }
      return answer;
    },
    close() { device.gatt.disconnect(); },
  };
}

// ATT error 0x80: the PDA's buffer holds a beam; wait and retry.
async function writeRetrying(chr, p) {
  for (let tries = 0; ; tries++) {
    try {
      return await chr.writeValueWithResponse(p);
    } catch (err) {
      if (tries >= 5 || p[0] !== PKT_START) throw err;
      await new Promise(r => setTimeout(r, 1000));
    }
  }
}

// ---- Client ----

export const KINDS = ["memo", "contact", "event", "todo"];

export class PdaLink {
  constructor(transport, client = "Web page") {
    this.t = transport;
    this.client = client;
  }

  // One request; resolves to the parsed response, or throws a LinkError.
  async request(headers, body) {
    for (let tries = 0; ; tries++) {
      const r = parseMessage(await this.t.send(buildMessage(headers, body)));
      if (r.headers.status === "ok") return r;
      const code = r.headers.error || "error";
      if (code === "busy" && tries < 5) {
        await new Promise(res => setTimeout(res, 1000));
        continue;
      }
      throw new LinkError(code, r.headers.message);
    }
  }

  hello() {
    return this.request({ op: "hello", client: this.client }).then(r => r.headers);
  }
  setTime(date = new Date()) {
    return this.request({ op: "time", utc: Math.floor(date.getTime() / 1000) });
  }
  notify(app, title, text) {
    return this.request({ op: "notify", app, title }, text);
  }

  startSync() { return this.request({ op: "sync-start", client: this.client }); }
  endSync() { return this.request({ op: "sync-end" }); }

  // All items of a kind: {rev, items: [{id, title}]}.
  async list(kind) {
    const items = [];
    let from = 0, rev;
    for (;;) {
      const r = await this.request({ op: "list", kind, from });
      rev = r.headers.rev;
      for (const line of r.text.split("\n")) {
        if (!line) continue;
        const tab = line.indexOf("\t");
        items.push({ id: line.slice(0, tab), title: line.slice(tab + 1) });
      }
      if (r.headers.more === undefined) break;
      from = parseInt(r.headers.more, 10);
    }
    return { rev, items };
  }
  async get(kind, id, rev) {
    return (await this.request({ op: "get", kind, id, rev })).text;
  }
  // Adds an item (or replaces `id`). Returns {id, rev}.
  async put(kind, text, id, rev) {
    const r = await this.request({ op: "put", kind, id, rev }, text);
    return { id: r.headers.id, rev: r.headers.rev };
  }
  async delete(kind, id, rev) {
    return (await this.request({ op: "delete", kind, id, rev })).headers.rev;
  }
}
