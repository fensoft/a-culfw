"""Lower-impact diagnostic4 capture; read-only, paced, continuously drained.

No promise of zero observer effect: compare recovery rates before/after.
Reuse capture_cube_radio's identity, protocol, CRC and durable byte boundaries.
"""
import argparse
import json
import re
import select
import socket
import time
from pathlib import Path
import capture_cube_radio as base


class ResponsiveSocket:
    def __init__(self, sock):
        self.sock = sock
        try:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except (AttributeError, OSError):
            pass
        self.quickack()

    def quickack(self):
        option = getattr(socket, 'TCP_QUICKACK', None)
        if option is not None:
            try:
                self.sock.setsockopt(socket.IPPROTO_TCP, option, 1)
            except (AttributeError, OSError):
                pass  # Linux hint, not a correctness requirement.

    def recv(self, size):
        self.quickack()
        data = self.sock.recv(size)
        self.quickack()
        return data

    def settimeout(self, value):
        if hasattr(self.sock, 'settimeout'):
            self.sock.settimeout(value)

    def sendall(self, value):
        return self.sock.sendall(value)

    def fileno(self):
        return self.sock.fileno()


class Console(base.Console):
    def __init__(self, sock, deadline=None, gap=0.5):
        super().__init__(ResponsiveSocket(sock), deadline)
        self.gap = gap
        self.next_query = 0
        self.background_bytes = 0

    def _discard_background(self):
        while b'\n' in self.pending:
            raw, self.pending = self.pending.split(b'\n', 1)
            if len(raw) > 512:
                raise ValueError('Oversized background console line')
            try:
                line = raw.decode('ascii').rstrip('\r')
            except UnicodeDecodeError as exc:
                raise ValueError('Non-ASCII background console line') from exc
            if re.match(r'Q[DLXGSEHJR][123]?\b', line):
                raise ValueError('Unsolicited diagnostic reply')
            # RF/echo/keepalive only: do not export raw unrelated console data.
        if len(self.pending) > 512:
            raise ValueError('Unbounded background console line')

    def idle_until(self, target):
        self._discard_background()
        while True:
            now = time.monotonic()
            if self.deadline is not None and now >= self.deadline:
                raise base.CaptureDeadline()
            remaining = target - now
            if remaining <= 0:
                return
            if self.deadline is not None:
                remaining = min(remaining, self.deadline - now)
            try:
                ready, _, _ = select.select([self.sock], [], [], min(1, remaining))
                if not ready:
                    continue
                self.sock.settimeout(max(0.001, min(1, remaining)))
                part = self.sock.recv(4096)
            except OSError as exc:
                raise base.ConsoleDisconnected('Idle console receive failed') from exc
            if not part:
                raise base.ConsoleDisconnected('Cube closed idle console')
            self.background_bytes += len(part)
            self.pending += part
            self._discard_background()

    def query(self, command, match):
        self.idle_until(self.next_query)
        try:
            return super().query(command, match)
        finally:
            self.next_query = time.monotonic() + self.gap


def signature(qd, ql):
    radio = dict(field.split('=') for field in qd.split()[1:])
    loop = dict(field.split('=') for field in ql.split()[1:])
    return {key: int((loop if key in ('reset', 'guard') else radio)[key], 16)
            for key in ('t', 'attempts', 'inits', 'mode', 'state', 'stage', 'waiting', 'reset', 'guard')}


def details_needed(old, new):
    return (old is None or any(old[key] != new[key] for key in ('attempts', 'inits', 'reset')) or
            any(old.get(key) != new.get(key) for key in ('rx_invalid','rx_crc','rx_dropped','rx_ack_busy')) or
            new['t'] < old['t'] or new['guard'] != 0 or new['waiting'] != 0 or
            new['mode'] != 3 or (not new['stage'] and new['state'] not in (0x0d, 0x13)))


def recovery_delta(old, new):
    if old is None or new['t'] < old['t'] or new['attempts'] < old['attempts']:
        return None
    return new['attempts'] - old['attempts']


def seed_journal(path, sink, mac, version):
    """Avoid re-downloading durable old incidents, never trust an unchecked ID."""
    if path is None:
        return {}
    if path.stat().st_size > base.MAX_BYTES:
        raise ValueError('Prior capture exceeds bound')
    raw = path.read_bytes()
    slots = {}
    for line in raw[:raw.rfind(b'\n')+1].splitlines():
        row = json.loads(line)
        if row.get('event') != 'incident' or (row.get('mac'), row.get('version')) != (mac, version):
            continue
        slot = row['slot']
        if type(slot) is not int or not 0 <= slot < 16 or len(row['raw_hex']) != 512:
            raise ValueError('Invalid prior journal record')
        incident = base.journal_record(bytes.fromhex(row['raw_hex']), row['sequence'])
        if incident['crc32'] != row['crc32']:
            raise ValueError('Prior journal CRC mismatch')
        sink.incident_ids.add((mac, version, incident['sequence'], incident['crc32']))
        if incident['sequence'] > slots.get(slot, 0):
            slots[slot] = incident['sequence']
    return slots


def collect(sock, expected_mac, sink, duration, interval, *, deadline=None, connection=1, seed=None):
    base.validate(expected_mac, duration, interval)
    console = Console(sock, deadline)
    try:
        version = console.query('V', lambda line: line.startswith('V ') and 'CUBe' in line)
        mac = console.query('Rim', lambda line: base.MAC.fullmatch(line.upper()))
        if mac.upper() != expected_mac.upper():
            raise ValueError('Cube MAC identity mismatch')
        if '-radio-diag4' not in version and '(Diagnostics: 4)' not in version:
            raise ValueError('Lean capture requires diagnostic4 firmware')
    except base.CaptureDeadline:
        sink.write(dict(event='deadline', stage='identity', connection=connection))
        return
    except (OSError, ValueError) as exc:
        sink.error('identity', exc, command=console.command, connection=connection)
        raise
    sink.write(dict(version=version, mac=mac, diagnostic=True, diag4=True, connection=connection,
                    journal=base.journal_supported(version),
                    capture_profile='lean1', interval=interval, query_gap=console.gap,
                    live_trace_atomic=False, journal_records_per_cycle=1))
    previous = None
    frozen_key = None
    journal = base.journal_supported(version)
    slots = seed_journal(seed, sink, mac, version) if journal else {}
    while True:
        started = time.monotonic()
        record = dict(connection=connection, capture_profile='lean1')
        try:
            record['qd'] = console.query('qd', base.QD.fullmatch)
            record['ql'] = console.query('ql', base.QL.fullmatch)
            current = signature(record['qd'], record['ql'])
            if 'rxpipe' in version or '(RX pipeline: 1)' in version:
                record['qr'] = console.query('qr', base.QR.fullmatch)
                fields = dict(field.split('=') for field in record['qr'].split()[1:])
                current.update(('rx_'+key,int(fields[key],16)) for key in ('invalid','crc','dropped','ack_busy'))
            record['ticks'] = f'{current["t"]:08X}'
            record['recovery_delta'] = recovery_delta(previous, current)
            reboot = previous is not None and current['t'] < previous['t']
            if reboot:
                slots.clear(); frozen_key = None
            record['detail_trigger'] = details_needed(previous, current)
            if record['detail_trigger']:
                record['live_trace_atomic'] = False
                for index in range(8):
                    record[f'qe{index}'] = console.query(f'qe{index}', base.EVENTS['QE3', index].fullmatch)
                record['qx'] = console.query('qx', base.QX.fullmatch)
            record['qg'] = console.query('qg', base.QG.fullmatch)
            fields = base.QG.fullmatch(record['qg']).groups()
            key, count = fields[:5], int(fields[4], 16)
            if fields[0] == '02' and not count:
                raise ValueError('Frozen frame has no events')
            if fields[0] == '02' and key != frozen_key:
                for index in range(8):
                    line = console.query(f'qj{index}', base.EVENTS['QJ3', index].fullmatch)
                    record[f'qj{index}'] = line
                    event = dict(field.split('=', 1) for field in line.split()[1:])
                    if int(event['seq'], 16) != int(fields[3], 16) or int(event['valid'], 16) != (index < count):
                        raise ValueError('Frozen event disagrees with latch')
                frozen_key = key
            elif fields[0] != '02':
                frozen_key = None
            if journal:
                base.collect_journal(console, sink, record, slots, (mac, version), max_records=1)
            record['background_bytes'] = console.background_bytes
        except base.CaptureDeadline:
            sink.write(dict(record, event='deadline', stage='sample', command=console.command))
            return
        except (OSError, ValueError) as exc:
            sink.write(dict(record, stage='sample', error=type(exc).__name__, command=console.command))
            raise
        sink.write(record)
        previous = current
        if duration == 0:
            return
        try:
            console.idle_until(started + interval)
        except base.CaptureDeadline:
            sink.write(dict(event='deadline', stage='idle', connection=connection))
            return
        except (OSError, ValueError) as exc:
            sink.error('idle', exc, connection=connection)
            raise


def run_capture(host, port, expected_mac, output, duration, interval=60, max_bytes=base.MAX_BYTES, *, connector=socket.create_connection, seed=None):
    base.validate(expected_mac, duration, interval)
    if not 30 <= interval <= 300 or type(port) is not int or not 1 <= port <= 65535:
        raise ValueError('Lean capture interval must be30..300s; valid TCP port required')
    sink = base.CaptureOutput(output, max_bytes)
    deadline = time.monotonic() + duration
    attempt, backoff = 0, 5
    while attempt == 0 or time.monotonic() < deadline:
        attempt += 1
        sink.write(dict(event='connect' if attempt == 1 else 'reconnect', connection=attempt))
        try:
            sock = connector((host, port), timeout=5 if duration == 0 else max(.001, min(5, deadline-time.monotonic())))
        except OSError as exc:
            sink.error('connect', exc, connection=attempt)
            if duration == 0:
                raise
        else:
            try:
                collect(sock, expected_mac, sink, duration, interval,
                        deadline=None if duration == 0 else deadline, connection=attempt, seed=seed)
                return
            except base.ConsoleDisconnected as exc:
                sink.error('disconnect', exc, connection=attempt)
                if duration == 0:
                    raise
            finally:
                sock.close()
        remaining = deadline - time.monotonic()
        if remaining <= 0 or duration == 0:
            return
        wait = min(backoff, remaining)
        sink.write(dict(event='retry_wait', seconds=wait, connection=attempt))
        time.sleep(wait)
        backoff = min(backoff * 2, 60)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', required=True)
    parser.add_argument('--expect-mac', required=True)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--duration', type=int, required=True)
    parser.add_argument('--port', type=int, default=2323)
    parser.add_argument('--interval', type=int, default=60)
    parser.add_argument('--max-bytes', type=int, default=base.MAX_BYTES)
    parser.add_argument('--seed-capture', type=Path, help='Preserved prior capture; reuse only CRC-verified matching journal exports')
    args = parser.parse_args()
    with args.out.open('x', encoding='utf-8', newline='\n') as output:
        run_capture(args.host, args.port, args.expect_mac, output, args.duration, args.interval, args.max_bytes, seed=args.seed_capture)


if __name__ == '__main__':
    main()
