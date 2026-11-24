// link_test.mjs — phone/web/pdalink.js against the simulator (docs/link.md).
// Usage: node link_test.mjs <pda-sim> <data-dir>
// Runs the packet/CRC unit checks, then starts the simulator with link.txt (which pairs
// the simulated phone and opens a TCP bridge) and drives a whole session through it.
import { spawn } from "node:child_process";
import { createConnection } from "node:net";
import { readFileSync, writeFileSync, mkdtempSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import assert from "node:assert/strict";
import {
  crc32, buildMessage, parseMessage, toPackets, Reassembler, PdaLink, LinkError,
} from "../../phone/web/pdalink.js";

const here = dirname(fileURLToPath(import.meta.url));
const [sim, dataDir] = process.argv.slice(2);
const enc = new TextEncoder();

// ---- Units ----
assert.equal(crc32(enc.encode("123456789")), 0xcbf43926);
{
  const msg = buildMessage({ op: "put", kind: "memo", id: undefined }, "héllo\nworld");
  const r = parseMessage(msg);
  assert.equal(r.headers.op, "put");
  assert.equal(r.headers.id, undefined);
  assert.equal(r.text, "héllo\nworld");
  for (const room of [1, 19, 243]) {
    const asm = new Reassembler();
    let out = null;
    for (const p of toPackets(msg, room)) out = asm.feed(p) || out;
    assert.deepEqual(out, msg);
  }
  const bad = toPackets(msg, 19);
  bad[1][3] ^= 1;
  const asm = new Reassembler();
  assert.throws(() => bad.forEach(p => asm.feed(p)), LinkError);
}
console.log("units ok");

// ---- Against the simulator ----
const port = 20000 + Math.floor(Math.random() * 20000);
const script = join(mkdtempSync(join(tmpdir(), "pdalink-")), "link.txt");
writeFileSync(script, readFileSync(join(here, "link.txt"), "utf8").replace("PORT", port));
const proc = spawn(sim, ["--headless", "--script", script, "--data-dir", dataDir, "--clean-data"],
                   { stdio: ["ignore", "inherit", "pipe"] });
let stderr = "";
const listening = new Promise((resolve, reject) => {
  proc.stderr.on("data", d => {
    stderr += d;
    process.stderr.write(d);
    if (stderr.includes("phone socket: listening")) resolve();
  });
  proc.on("exit", c => reject(new Error(`simulator exited (${c}) before listening`)));
});
const exited = new Promise(resolve => proc.on("exit", resolve));
await listening;

function tcpTransport(sock) {
  let buf = Buffer.alloc(0), waiting = null;
  sock.on("data", d => {
    buf = Buffer.concat([buf, d]);
    if (buf.length >= 4) {
      const len = buf.readUInt32LE(0);
      if (buf.length >= 4 + len && waiting) {
        const msg = new Uint8Array(buf.subarray(4, 4 + len));
        buf = buf.subarray(4 + len);
        const w = waiting;
        waiting = null;
        w(msg);
      }
    }
  });
  return {
    send(message) {
      return new Promise(resolve => {
        waiting = resolve;
        const h = Buffer.alloc(4);
        h.writeUInt32LE(message.length);
        sock.write(Buffer.concat([h, Buffer.from(message)]));
      });
    },
  };
}

const sock = createConnection(port, "127.0.0.1");
await new Promise(r => sock.on("connect", r));
const link = new PdaLink(tcpTransport(sock), "Node test");

const hello = await link.hello();
assert.equal(hello.api, "1");
assert.equal(hello.sync, "closed");
await link.setTime(new Date(Date.UTC(2026, 10, 21, 9, 30)));
assert.equal((await link.hello()).time, String(Date.UTC(2026, 10, 21, 9, 30) / 1000));
await link.notify("Messages", "Sam", "On my way");
await assert.rejects(link.list("memo"), e => e.code === "no-sync");

await link.startSync();
assert.equal((await link.hello()).sync, "open");
// Memos (the Memo Pad holds 2,000; "full" is checked in test_memo.c)
const ids = [];
for (let i = 0; i < 128; i++) ids.push((await link.put("memo", `Memo ${i}\nline`)).id);
let memos = await link.list("memo");
assert.equal(memos.items.length, 128);
assert.equal(memos.items[0].title, "Memo 0");
assert.equal(memos.items[127].title, "Memo 127");
assert.equal((await link.request({ op: "list", kind: "memo", from: 120 })).text.split("\n")[0],
             `${ids[120]}\tMemo 120`);
assert.equal(await link.get("memo", ids[5]), "Memo 5\nline");
await link.put("memo", "Memo 5\nchanged", ids[5]);
assert.equal(await link.get("memo", ids[5]), "Memo 5\nchanged");
await link.delete("memo", ids[0]);
memos = await link.list("memo");
assert.equal(memos.items.length, 127);
// A long memo (several kilobytes) in one message
const long = "Long\n" + "x".repeat(4000);
const lid = (await link.put("memo", long)).id;
assert.equal(await link.get("memo", lid), long);
const mid = (await link.put("memo", "y".repeat(5000))).id; // over the old 4 KB memo limit
assert.equal((await link.get("memo", mid)).length, 5000);
await assert.rejects(link.put("memo", "y".repeat(9000)), e => e.code === "too-big"); // > 8 KB
// A private memo carries its mark line both ways, as in the file
const pid = (await link.put("memo", "<!-- private -->\nSecret\nline")).id;
assert.equal(await link.get("memo", pid), "<!-- private -->\nSecret\nline");
assert.equal(readFileSync(join(dataDir, "sd/PDA/memos", pid), "utf8"), "<!-- private -->\nSecret\nline\n");
await link.put("memo", "Not secret", pid, (await link.list("memo")).rev); // no mark: not private
assert.equal(await link.get("memo", pid), "Not secret");

// Events: long titles, so list() has to follow "more:"
const summary = "Meeting about the quarterly planning of the garden committee, room 4";
for (let i = 0; i < 110; i++) {
  const day = String(1 + (i % 28)).padStart(2, "0");
  await link.put("event", "BEGIN:VCALENDAR\nVERSION:2.0\nBEGIN:VEVENT\n" +
    `UID:ev${i}@test\nDTSTART:202612${day}T090000Z\nDTEND:202612${day}T100000Z\n` +
    `SUMMARY:${summary} ${i}\nEND:VEVENT\nEND:VCALENDAR\n`);
}
const page = await link.request({ op: "list", kind: "event" });
assert.ok(page.headers.more !== undefined, "one response held all events");
const events = await link.list("event");
assert.equal(events.items.length, 110);
assert.equal(new Set(events.items.map(e => e.id)).size, 110);

// Contacts and to-dos use positions and revisions
let { rev } = await link.list("contact");
await link.put("contact", "BEGIN:VCARD\nVERSION:3.0\nN:Ng;Ana;;;\nFN:Ana Ng\nEND:VCARD\n");
let contacts = await link.list("contact");
assert.equal(contacts.items.length, 1);
assert.notEqual(contacts.rev, rev);
const card = await link.get("contact", contacts.items[0].id, contacts.rev);
assert.match(card, /FN:Ana Ng/);
await assert.rejects(link.get("contact", "0", rev), e => e.code === "changed");
await link.put("todo", JSON.stringify({ text: "Water plants", priority: 2 }));
const todos = await link.list("todo");
assert.equal(todos.items[0].title, "Water plants");
await link.delete("todo", todos.items[0].id, todos.rev);
assert.equal((await link.list("todo")).items.length, 0);

await link.endSync();
await assert.rejects(link.list("memo"), e => e.code === "no-sync");
sock.end();

const code = await exited;
assert.equal(code, 0, "simulator script failed");
assert.ok(!/script failure/.test(stderr));
console.log("pdalink.js against the simulator: ok");
