// Board-specific SAM-BA ROM client. No firmware, applets or third-party scripts
// are downloaded. All flash accesses use aligned 32-bit monitor commands.
export const FLASH = 0x100000;
export const APP = 0x104000;
export const PAGE = 256;
const EFC = 0xffffff60;
const hex = n => (n >>> 0).toString(16).toUpperCase();

export class SerialTransport {
  constructor(port, timeout = 5000) {
    this.port = port;
    this.timeout = timeout;
    this.buffer = [];
    this.error = null;
  }
  async open() {
    await this.port.open({ baudRate: 115200, dataBits: 8, stopBits: 1, parity: 'none', flowControl: 'none' });
    this.reader = this.port.readable.getReader();
    this.writer = this.port.writable.getWriter();
    this.pump = this.receive();
  }
  async receive() {
    try {
      while (true) {
        const { value, done } = await this.reader.read();
        if (done) break;
        this.buffer.push(...value);
        this.wake?.();
      }
      this.error = new Error('Serial connection closed. Reconnect the Cube.');
    } catch (e) { this.error = e; }
    finally { this.wake?.(); }
  }
  async send(command) {
    if (this.error) throw this.error;
    await this.writer.write(new TextEncoder().encode(command));
  }
  async read(length) {
    const deadline = Date.now() + this.timeout;
    while (this.buffer.length < length) {
      if (this.error) throw this.error;
      const remaining = deadline - Date.now();
      if (remaining <= 0) {
        this.error = new Error('SAM-BA timed out. Disconnect, check J1 is open, reconnect and try again.');
        throw this.error;
      }
      await new Promise(resolve => {
        const timer = setTimeout(resolve, remaining);
        this.wake = () => { clearTimeout(timer); resolve(); };
      });
      this.wake = null;
    }
    return Uint8Array.from(this.buffer.splice(0, length));
  }
  async close() {
    try { await this.reader?.cancel(); } catch { /* unplugged */ }
    await this.pump;
    this.reader?.releaseLock();
    this.writer?.releaseLock();
    try { await this.port.close(); } catch { /* already closed */ }
  }
}

export function identify(cidr) {
  const size = (cidr >>> 8) & 15;
  if (((cidr >>> 20) & 255) !== 0x75 || ((cidr >>> 5) & 7) !== 2 ||
      ((cidr >>> 28) & 7) !== 2 || ((cidr >>> 12) & 15) !== 0 || ![9, 10].includes(size)) {
    throw new Error(`Unsupported chip ID 0x${hex(cidr)}. Only AT91SAM7X256/512 are supported.`);
  }
  return { cidr, name: size === 9 ? 'AT91SAM7X256' : 'AT91SAM7X512', size: size === 9 ? 262144 : 524288 };
}

export function validateImage(data, limit, name) {
  if (!(data instanceof Uint8Array) || data.length < 32 || data.length > limit) {
    throw new Error(`${name}: expected a raw Cube binary, 32–${limit} bytes.`);
  }
  // The supplied Cube startup begins with ARM LDR instructions, not a Cortex-M
  // stack pointer. Also accept a conventional ARM unconditional reset branch.
  const word = new DataView(data.buffer, data.byteOffset, data.byteLength).getUint32(0, true);
  if ((word >>> 24) !== 0xe5 && (word >>> 24) !== 0xea) {
    throw new Error(`${name}: missing ARM startup instruction. Extract the correct .bin from the release ZIP.`);
  }
}

export class Samba {
  constructor(transport) { this.io = transport; }
  async word(address) {
    await this.io.send(`w${hex(address)},4#`);
    const bytes = await this.io.read(4);
    return new DataView(bytes.buffer, bytes.byteOffset, 4).getUint32(0, true);
  }
  async write(address, value) { await this.io.send(`W${hex(address)},${hex(value)}#`); }
  async connect() {
    await this.io.send('N#'); // USB ROM starts in interactive mode; switch to binary.
    const ack = await this.io.read(2);
    if (ack[0] !== 10 || ack[1] !== 13) throw new Error('Unexpected SAM-BA handshake. Use the J1 ROM recovery port.');
    this.chip = identify(await this.word(0xfffff240));
    // Derive MCK from the Cube's 18.432 MHz crystal and live PMC configuration.
    // Do not change the clock while the ROM USB stack is running.
    const mckr = await this.word(0xfffffc30);
    const pllr = await this.word(0xfffffc2c);
    const source = mckr & 3;
    const prescaler = (mckr >>> 2) & 7;
    const divider = pllr & 255;
    const main = 18432000;
    this.mck = (source === 1 ? main : source === 3 && divider ?
      main * (((pllr >>> 16) & 2047) + 1) / divider : 0) / (2 ** prescaler);
    if (prescaler === 7 || this.mck < 1000000 || this.mck > 55000000) {
      throw new Error('Unexpected ROM clock configuration; refusing flash writes.');
    }
    return this.chip;
  }
  async ready(efc) {
    const deadline = Date.now() + 5000;
    while (Date.now() < deadline) {
      const status = await this.word(efc + 8);
      if (status & 12) throw new Error(`Flash controller error 0x${hex(status)} (locked region or programming error).`);
      if (status & 1) return status;
      await new Promise(resolve => setTimeout(resolve, 5));
    }
    throw new Error('Flash controller did not become ready.');
  }
  async command(efc, command, argument = 0) {
    await this.ready(efc);
    const cycles = command === 1 ? Math.ceil(this.mck / 2000000) * 3 : Math.ceil(this.mck / 1000000);
    await this.write(efc, (cycles << 16) | (1 << 8)); // 1 wait state; erase before programming.
    await this.write(efc + 4, (0x5a000000 | (argument << 8) | command) >>> 0);
    return await this.ready(efc);
  }
  location(address) {
    const offset = address - FLASH;
    if (!this.chip || offset < 0 || offset >= this.chip.size || address % PAGE) throw new Error('Flash address out of range.');
    return { efc: EFC + (offset >= 262144 ? 16 : 0), page: Math.floor((offset % 262144) / PAGE) };
  }
  async program(data, address, progress = () => {}, cancelled = () => false) {
    if (!this.chip || address + Math.ceil(data.length / PAGE) * PAGE > FLASH + this.chip.size) throw new Error('Image exceeds flash capacity.');
    for (let offset = 0; offset < data.length; offset += PAGE) {
      if (cancelled()) throw new Error('Stopped between pages. Boot-from-flash was not enabled. Reflash before restarting.');
      const target = address + offset;
      const { efc, page } = this.location(target);
      const status = await this.ready(efc);
      if (status & (1 << (16 + Math.floor(page / 64)))) await this.command(efc, 4, page); // Unlock only a touched region.
      const bytes = new Uint8Array(PAGE).fill(255);
      bytes.set(data.subarray(offset, offset + PAGE));
      const view = new DataView(bytes.buffer);
      for (let i = 0; i < PAGE; i += 4) await this.write(target + i, view.getUint32(i, true));
      await this.command(efc, 1, page);
      // Read every programmed word back, including padding, before continuing.
      for (let i = 0; i < PAGE; i += 4) {
        if (await this.word(target + i) !== view.getUint32(i, true)) throw new Error(`Verification failed at 0x${hex(target + i)}. Boot-from-flash was not enabled.`);
      }
      progress(Math.min(offset + PAGE, data.length), data.length);
    }
  }
  async disableBootFromFlash() {
    const status = await this.command(EFC, 0xd, 2);
    if (status & (1 << 10)) throw new Error('Could not disable boot-from-flash; refusing to program.');
  }
  async bootFromFlash() {
    const status = await this.command(EFC, 0xb, 2); // Set GPNVM2, never security bit.
    if (!(status & (1 << 10))) throw new Error('Boot-from-flash bit did not verify.');
  }
}
