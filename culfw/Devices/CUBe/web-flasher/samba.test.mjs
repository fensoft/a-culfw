import assert from 'node:assert/strict';
import { test } from 'node:test';
import { ReadableStream, WritableStream } from 'node:stream/web';
import { Samba, SerialTransport, identify, validateImage, FLASH, APP } from './samba.js';

// An independent monitor/EFC model: latch writes are invisible until the page
// command is committed; reads are little-endian and deliberately fragmented.
class RomPort {
  constructor(cidr = 0x275b0940) {
    this.cidr = cidr; this.memory = new Map(); this.latches = new Map(); this.commands = [];
    this.status = [1 | (1 << 10) | (1 << 16), 1 | (1 << 16)];
    this.controller = null;
  }
  async open(options) {
    assert.equal(options.flowControl, 'none');
    this.readable = new ReadableStream({ start: c => { this.controller = c; } });
    this.writable = new WritableStream({ write: data => this.receive(new TextDecoder().decode(data)) });
  }
  async close() { this.closed = true; }
  reply(bytes) { for (const byte of bytes) this.controller.enqueue(Uint8Array.of(byte)); }
  receive(command) {
    this.commands.push(command);
    if (this.silent) return;
    if (command === 'N#') { this.reply(this.badHandshake ? [13, 10] : [10, 13]); return; }
    const match = /^([wW])([0-9A-F]+),([0-9A-F]+)#$/.exec(command);
    assert.ok(match, `Invalid command ${command}`);
    const [, operation, rawAddress, rawValue] = match;
    const address = parseInt(rawAddress, 16), value = parseInt(rawValue, 16);
    if (operation === 'w') {
      assert.equal(value, 4);
      let word = address === 0xfffff240 ? this.cidr :
        address === 0xfffffc30 ? (this.badClock ? 0 : 7) : // PLL / 2
        address === 0xfffffc2c ? ((124 << 16) | 24) : // 18.432 * 125 / 24 = 96 MHz
        address === 0xffffff68 ? this.status[0] :
        address === 0xffffff78 ? this.status[1] :
        this.memory.get(address) ?? 0xffffffff;
      if (this.corrupt && address === FLASH) word ^= 1;
      const bytes = new Uint8Array(4); new DataView(bytes.buffer).setUint32(0, word >>> 0, true);
      this.reply(bytes); return;
    }
    if (address >= FLASH && address < 0x180000) {
      assert.equal(address % 4, 0); this.latches.set(address, value); return;
    }
    if (address === 0xffffff60 || address === 0xffffff70) {
      assert.equal(value & 128, 0); // Erase before program must be enabled.
      this.mode = value; return;
    }
    assert.ok([0xffffff64, 0xffffff74].includes(address));
    assert.equal(value >>> 24, 0x5a);
    const bank = address === 0xffffff64 ? 0 : 1;
    const cmd = value & 15, page = (value >>> 8) & 1023;
    assert.ok([1, 4, 11, 13].includes(cmd), 'Never lock, erase-all or set security');
    if (cmd === 4) { this.status[bank] &= ~(1 << (16 + Math.floor(page / 64))); }
    if (cmd === 11) { assert.equal(page, 2); this.status[0] |= 1 << 10; }
    if (cmd === 13) { assert.equal(page, 2); this.status[0] &= ~(1 << 10); }
    if (cmd === 1) {
      assert.equal(this.mode, (72 << 16) | 256);
      const start = FLASH + bank * 262144 + page * 256;
      assert.equal(this.status[bank] & (1 << (16 + Math.floor(page / 64))), 0, 'Unlock before programming');
      for (let i = 0; i < 256; i += 4) {
        assert.ok(this.latches.has(start + i), 'Every latch must be loaded');
        this.memory.set(start + i, this.latches.get(start + i));
      }
      this.latches.clear();
      if (this.programError) this.status[bank] |= 8;
    }
  }
}
async function setup(cidr) {
  const port = new RomPort(cidr), io = new SerialTransport(port, 30);
  await io.open();
  return { port, io, client: new Samba(io) };
}
const image = (size = 273) => { const data = new Uint8Array(size).map((_, i) => i & 255); data.set([0x78, 0, 0x9f, 0xe5]); return data; };

test('identifies supported variants and rejects other SAM families / sizes', () => {
  assert.equal(identify(0x275b0941).size, 262144);
  assert.equal(identify(0x275c0a40).size, 524288);
  for (const cidr of [0, 0x270b0940, 0x275b0840, 0x275b1940]) assert.throws(() => identify(cidr), /Unsupported/);
});
test('rejects ZIP, empty, Cortex-M and oversized firmware', () => {
  validateImage(image(), 16384, 'bootloader');
  for (const data of [new Uint8Array(), new Uint8Array(100), new Uint8Array([0x50, 0x4b]), image(16385)]) {
    assert.throws(() => validateImage(data, 16384, 'bootloader'));
  }
});
test('fragmented serial handshake, page programming, padding, verification and boot bit', async () => {
  const { port, io, client } = await setup();
  try {
    await client.connect(); assert.equal(client.mck, 48000000);
    await client.disableBootFromFlash(); assert.equal(port.status[0] & 1024, 0);
    const progress = []; await client.program(image(), FLASH, done => progress.push(done));
    assert.deepEqual(progress, [256, 273]);
    assert.equal(port.memory.get(FLASH + 276), 0xffffffff);
    assert.equal(port.status[0] & 1024, 0);
    await client.bootFromFlash(); assert.equal(port.status[0] & 1024, 1024);
  } finally { await io.close(); }
  assert.ok(port.closed);
});
test('512 KB crossing uses EFC1 and bank-relative page numbers', async () => {
  const { port, io, client } = await setup(0x275c0a40);
  try {
    await client.connect(); await client.disableBootFromFlash();
    await client.program(image(512), FLASH + 262144 - 256);
    assert.ok(port.commands.includes('WFFFFFF64,5A03FF01#'));
    assert.ok(port.commands.includes('WFFFFFF74,5A000001#'));
    assert.throws(() => client.location(FLASH + 524288), /out of range/);
  } finally { await io.close(); }
});
test('app starts at 0x104000; 256 KB chip rejects oversized writes without modifying flash', async () => {
  const { port, io, client } = await setup();
  try {
    await client.connect(); await client.program(image(256), APP);
    assert.ok(port.memory.has(APP)); assert.ok(!port.memory.has(FLASH));
    const before = port.commands.length;
    await assert.rejects(client.program(image(257), FLASH + 262144 - 256), /exceeds/);
    assert.equal(port.commands.length, before);
  } finally { await io.close(); }
});
test('verification and controller errors abort with boot-from-flash disabled', async () => {
  for (const failure of ['corrupt', 'programError']) {
    const { port, io, client } = await setup();
    try {
      await client.connect(); await client.disableBootFromFlash(); port[failure] = true;
      await assert.rejects(client.program(image(), FLASH), /Verification failed|controller error/);
      assert.equal(port.status[0] & 1024, 0);
    } finally { await io.close(); }
  }
});
test('cancellation stops between complete verified pages', async () => {
  const { port, io, client } = await setup();
  try {
    await client.connect(); await client.disableBootFromFlash(); let stop = false;
    await assert.rejects(client.program(image(512), FLASH, () => { stop = true; }, () => stop), /Stopped/);
    assert.equal(port.memory.size, 64); assert.equal(port.status[0] & 1024, 0);
  } finally { await io.close(); }
});
test('wrong handshake, unsupported device and invalid clock fail before writes', async () => {
  for (const failure of ['badHandshake', 'badClock', 'unsupported']) {
    const { port, io, client } = await setup(failure === 'unsupported' ? 0 : undefined);
    try {
      port[failure] = true; await assert.rejects(client.connect());
      assert.ok(!port.commands.some(command => command.startsWith('W')));
    } finally { await io.close(); }
  }
});
test('serial timeout poisons the connection; late data cannot be reused', async () => {
  const { port, io, client } = await setup();
  try {
    port.silent = true; await assert.rejects(client.connect(), /timed out/);
    port.reply([10, 13]); await assert.rejects(client.connect(), /timed out/);
  } finally { await io.close(); }
});
test('unplug rejects a pending read and releases locks', async () => {
  const { port, io } = await setup();
  const pending = io.read(4); port.controller.error(new Error('USB unplugged'));
  await assert.rejects(pending, /USB unplugged/); await io.close();
  assert.ok(port.closed);
});
