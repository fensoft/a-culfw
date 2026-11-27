import assert from 'node:assert/strict';
import { test } from 'node:test';
import { validateMqtt, configureMqtt, readMqtt } from './mqtt.js';

const settings = { broker: '192.168.1.10', port: '1883', username: 'cube user', password: 'test secret' };
class Console {
  constructor() { this.sent = []; this.queue = []; this.values = { ip: '0.0.0.0', port: '1883', user: '', pass: '' }; this.stored = false; }
  async send(command) {
    this.sent.push(command);
    let response;
    if (command === 'qmshow\n') {
      if (this.unsupported) throw new Error('No reply');
      const v = this.stored && this.mismatch ? { ...this.values, ip: '192.168.1.99' } : this.values;
      response = `MQTT pending ip=${v.ip} port=${v.port} user=${v.user ? 'set' : 'empty'} pass=${v.pass ? 'set' : 'empty'} stored=${this.stored ? 'yes' : 'no'}; qmsave to apply`;
    } else if (command === 'qmsave\n') {
      this.stored = !this.failSave;
      response = this.failSave ? 'MQTT ERROR: not saved; check values or storage' : 'MQTT saved';
    } else {
      const match = /^qm(ip|port|user|pass)([^\n]*)\n$/.exec(command);
      assert.ok(match); this.values[match[1]] = match[2]; response = 'MQTT staged';
    }
    this.queue.push(...new TextEncoder().encode(`\r\nZ123456\r\n${response}\r\n`));
  }
  async read(size) { assert.equal(size, 1); if (!this.queue.length) throw new Error('No reply'); return Uint8Array.of(this.queue.shift()); }
}
test('MQTT validates IPv4, port and UTF-8 credential limits before any write', () => {
  assert.equal(validateMqtt({ ...settings, broker: '192.168.001.010' }).broker, '192.168.1.10');
  for (const fields of [{ broker: 'homeassistant.local' }, { broker: '0.0.0.0' }, { broker: '256.1.1.1' }, { broker: '224.1.1.1' }, { port: '1883\nqmsave' }, { port: 0 }, { port: 65536 }, { username: 'bad\nqmsave' }, { password: 'é'.repeat(49) }, { username: '', password: 'secret' }]) {
    assert.throws(() => validateMqtt({ ...settings, ...fields }));
  }
  validateMqtt({ ...settings, password: 'é'.repeat(48) });
});
test('MQTT probes firmware, stages settings, saves and verifies persistence amid radio output', async () => {
  const io = new Console();
  const result = await configureMqtt(io, settings);
  assert.equal(result.broker, settings.broker); assert.equal(result.port, 1883);
  assert.equal(result.summary, 'MQTT pending ip=192.168.1.10 port=1883 user=set pass=set stored=yes; qmsave to apply');
  assert.ok(!result.summary.includes(settings.password));
  assert.deepEqual(io.sent, ['qmshow\n', 'qmip192.168.1.10\n', 'qmport1883\n', 'qmusercube user\n', 'qmpasstest secret\n', 'qmsave\n', 'qmshow\n']);
  assert.equal(io.stored, true);
});
test('MQTT anonymous access explicitly clears both credentials', async () => {
  const io = new Console(); io.values.user = 'old'; io.values.pass = 'old';
  await configureMqtt(io, { ...settings, username: '', password: '' });
  assert.ok(io.sent.includes('qmuser\n')); assert.ok(io.sent.includes('qmpass\n'));
  assert.equal(io.values.user, ''); assert.equal(io.values.pass, '');
});
test('MQTT unsupported firmware receives only the read-only probe', async () => {
  const io = new Console(); io.unsupported = true;
  await assert.rejects(configureMqtt(io, settings)); assert.deepEqual(io.sent, ['qmshow\n']);
});
test('MQTT rejects save failures and does not report success or expose arbitrary serial output', async () => {
  const io = new Console(); io.failSave = true;
  await assert.rejects(configureMqtt(io, settings), error => /could not save/.test(error.message) && !error.message.includes(settings.password));
  assert.equal(io.stored, false); assert.equal(io.sent.at(-1), 'qmsave\n');
});
test('MQTT invalid credentials cannot inject serial commands', async () => {
  const io = new Console();
  await assert.rejects(configureMqtt(io, { ...settings, password: 'secret\nB01' }));
  assert.deepEqual(io.sent, []);
});
test('MQTT load sends only qmshow and returns configuration flags without credentials', async () => {
  const io = new Console(); io.values = { ip: '10.0.0.2', port: '1884', user: 'private-user', pass: 'private-password' }; io.stored = true;
  const result = await readMqtt(io);
  assert.deepEqual(io.sent, ['qmshow\n']);
  assert.equal(result.broker, '10.0.0.2'); assert.equal(result.port, 1884);
  assert.equal(result.usernameSet, true); assert.equal(result.passwordSet, true); assert.equal(result.stored, true);
  assert.ok(!JSON.stringify(result).includes('private-'));
});
test('MQTT load supports disabled and unsaved configurations', async () => {
  const io = new Console();
  const result = await readMqtt(io);
  assert.equal(result.broker, '0.0.0.0'); assert.equal(result.stored, false);
  assert.equal(result.usernameSet, false); assert.equal(result.passwordSet, false);
  assert.deepEqual(io.sent, ['qmshow\n']);
});
test('MQTT load rejects invalid reported broker and port', async () => {
  for (const fields of [{ ip: '999.0.0.1' }, { port: '0' }, { port: '65536' }]) {
    const io = new Console(); Object.assign(io.values, fields);
    await assert.rejects(readMqtt(io), /invalid MQTT settings/);
    assert.deepEqual(io.sent, ['qmshow\n']);
  }
});
test('MQTT save rejects a mismatched qmshow verification', async () => {
  const io = new Console(); io.mismatch = true;
  await assert.rejects(configureMqtt(io, settings), /did not match qmshow/);
  assert.equal(io.sent.at(-1), 'qmshow\n');
});
