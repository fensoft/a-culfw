export function validateMqtt({ broker, port, username = '', password = '' }) {
  broker = broker.trim();
  const octets = broker.split('.');
  if (octets.length !== 4 || octets.some(n => !/^\d{1,3}$/.test(n) || Number(n) > 255) ||
      Number(octets[0]) < 1 || Number(octets[0]) >= 224) {
    throw new Error('Enter the broker’s LAN IPv4 address, for example 192.168.1.10.');
  }
  if (!/^\d{1,5}$/.test(String(port)) || Number(port) < 1 || Number(port) > 65535) {
    throw new Error('MQTT port must be between 1 and 65535.');
  }
  for (const [name, value] of [['Username', username], ['Password', password]]) {
    if (/[\x00-\x1f\x7f]/.test(value) || new TextEncoder().encode(value).length > 96) {
      throw new Error(`${name} must be at most 96 UTF-8 bytes and contain no control characters.`);
    }
  }
  if (password && !username) throw new Error('A password requires a username. Leave both empty for anonymous access.');
  return { broker: octets.map(Number).join('.'), port: Number(port), username, password };
}

async function reply(io, matches) {
  const deadline = Date.now() + 10000;
  let line = '';
  while (Date.now() < deadline) {
    const [byte] = await io.read(1);
    if (byte === 10 || byte === 13) {
      if (line.startsWith('MQTT ERROR:')) throw new Error('The Cube rejected the settings or could not save them. Check values and firmware; reconnect before retrying.');
      if (matches(line)) return line;
      line = '';
    } else if (line.length < 256) line += String.fromCharCode(byte);
    else throw new Error('Unexpected serial output. Select the running Cube firmware’s serial port.');
  }
  throw new Error('No MQTT configuration reply. Select the running Cube firmware’s serial port and check firmware support.');
}

export async function readMqtt(io) {
  await io.send('qmshow\n');
  const pattern = /^MQTT pending ip=(\d{1,3}(?:\.\d{1,3}){3}) port=(\d{1,5}) user=(set|empty) pass=(set|empty) stored=(yes|no); qmsave to apply$/;
  const summary = await reply(io, line => pattern.test(line));
  const [, broker, port, user, pass, stored] = pattern.exec(summary);
  if (broker.split('.').some(n => Number(n) > 255) || Number(port) < 1 || Number(port) > 65535) {
    throw new Error('The Cube returned invalid MQTT settings.');
  }
  return { broker, port: Number(port), usernameSet: user === 'set', passwordSet: pass === 'set', stored: stored === 'yes', summary };
}

export async function configureMqtt(io, settings) {
  const s = validateMqtt(settings);
  // Probe before sending credentials. No SAM-BA commands are sent here.
  await readMqtt(io);
  for (const command of [`qmip${s.broker}`, `qmport${s.port}`, `qmuser${s.username}`, `qmpass${s.password}`]) {
    await io.send(command + '\n');
    await reply(io, line => line === 'MQTT staged');
  }
  await io.send('qmsave\n');
  await reply(io, line => line === 'MQTT saved');
  const result = await readMqtt(io);
  if (result.broker !== s.broker || result.port !== s.port || !result.stored ||
      result.usernameSet !== !!s.username || result.passwordSet !== !!s.password) {
    throw new Error('Saved MQTT settings did not match qmshow.');
  }
  return result;
}
