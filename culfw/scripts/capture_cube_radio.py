"""Bounded, identity-checked CUL console capture. Never resets or writes settings."""
import argparse
from datetime import datetime, timezone
import json
import io
import os
from pathlib import Path
import re
import socket
import struct
import time
import zlib

COMMANDS = frozenset(('V', 'Rim', 't', 'C35', 'C3A', 'C3B', 'qd', 'ql', 'qx', 'qg', 'qr',
                      'qe0', 'qe1', 'qe2', 'qe3', 'qe4', 'qe5', 'qe6', 'qe7',
                      'qj0', 'qj1', 'qj2', 'qj3', 'qj4', 'qj5', 'qj6', 'qj7'))
MAC = re.compile(r'(?:[0-9A-F]{2}:){5}[0-9A-F]{2}')
MAX_DURATION = 72 * 3600
MAX_BYTES = 32 * 1024 * 1024
QG = re.compile(r'QG3 state=(0[012]) off_t=([0-9A-Fa-f]{8}) '
                r'frozen_t=([0-9A-Fa-f]{8}) seq=([0-9A-Fa-f]{2}) '
                r'count=(0[0-8]) observer_source=([0-9A-Fa-f]{2}) '
                r'observer_conn=([0-9A-Fa-f]{2})')
HEX = {width: r'[0-9A-Fa-f]{' + str(width) + '}' for width in (2, 4, 8)}
JOURNAL_COMMAND = re.compile(r'qh0[0-9A-F]0[0-7]')
QS = re.compile(r'QS1 ready=(00|01) ids=([0-9A-F]{8}(?:,[0-9A-F]{8}){15})')
QH = re.compile(r'QH1 slot=(0[0-9A-F]) chunk=(0[0-7]) valid=(?:'
                r'00 seq=00000000|01 seq=([0-9A-F]{8}) data=([0-9A-F]{64}))')


def journal_status(console):
    line = console.query('qs', QS.fullmatch)
    ready, values = QS.fullmatch(line).groups()
    ids = tuple(int(value, 16) for value in values.split(','))
    if (ready == '00' and any(ids)) or len(set(ids) - {0}) != sum(bool(i) for i in ids):
        raise ValueError('Incoherent journal status')
    return line, ids


def journal_record(raw, sequence):
    if len(raw) != 256:
        raise ValueError('Truncated journal record')
    magic, schema, reason, length, seq, tick, reset, crc = struct.unpack('<4sBBHIIII', raw[:24])
    if magic != b'CJI1' or schema != 1 or not reason or length > 232 or not seq or seq != sequence:
        raise ValueError('Invalid journal header')
    if zlib.crc32(raw[:20] + raw[24:24+length]) != crc:
        raise ValueError('Journal CRC mismatch')
    return dict(schema=schema, reason=reason, length=length, sequence=seq,
                tick=tick, reset=reset, crc32=f'{crc:08x}', raw_hex=raw.hex())


def collect_journal(console, sink, record, slots, identity, *, max_records=None):
    if max_records is not None and (type(max_records) is not int or not 1 <= max_records <= 16):
        raise ValueError('Journal export limit must be1..16')
    record['qs'], ids = journal_status(console)
    exported = 0
    for slot, sequence in enumerate(ids):
        if not sequence or slots.get(slot) == sequence:
            continue
        if max_records is not None and exported >= max_records:
            break
        chunks = []
        # Keep raw partial protocol evidence in the sample until durable export.
        partial = record['journal_partial'] = dict(slot=slot, sequence=sequence, chunks=[])
        for chunk in range(8):
            line = console.query(f'qh{slot:02X}{chunk:02X}', QH.fullmatch)
            partial['chunks'].append(line)
            actual_slot, actual_chunk, seq, data = QH.fullmatch(line).groups()
            if (int(actual_slot,16) != slot or int(actual_chunk,16) != chunk or
                    seq is None or int(seq,16) != sequence):
                raise ValueError('Incoherent journal chunk')
            chunks.append(bytes.fromhex(data))
        incident = journal_record(b''.join(chunks), sequence)
        _, current_ids = journal_status(console)
        if current_ids[slot] != sequence:
            raise ValueError('Journal slot changed during export')
        key = (*identity, sequence, incident['crc32'])
        if key not in sink.incident_ids:
            sink.write(dict(incident, event='incident', slot=slot,
                            mac=identity[0], version=identity[1],
                            connection=record.get('connection')))
            sink.incident_ids.add(key)  # Only after flush and fsync succeed.
        slots[slot] = sequence
        exported += 1
        del record['journal_partial']


def fields_pattern(fields):
    return ''.join(' ' + name + '=' + HEX[width] for name, width in fields)


QD = re.compile('QD1' + fields_pattern((
    ('t',8),('mode',2),('state',2),('gdo',2),('rx',2),('tx',2),('stage',2),('ack',2),
    ('since',8),('tasks',8),('task_t',8),('checks',8),('busy',8),('high',8),
    ('frames',8),('frame_t',8),('inits',8),('attempts',8),('returns',8),
    ('attempt_t',8),('fault',2),('fault_rx',2),('fault_tx',2),('waiting',2))))
QR = re.compile('QR1' + fields_pattern(tuple((key,8) for key in (
    't','frames','invalid','crc','dropped','ack_busy','highwater','queued','max_gap','max_wait'))))
QL = re.compile('QL2' + fields_pattern((
    ('t',8),('loops',8),('phase',2),('phase_t',8),('max',8),('irq',8),('usb',8),
    ('reset',8),('svc_free',4),('irq_free',4),('guard',2),('seq',2))) + r' count=0[0-8]')
QX = re.compile(r'QX2 valid=(?:00|01' + fields_pattern((
    ('kind',8),('fault_lr',8),('spsr',8),('cpsr',8),('sp',8),('bank_lr',8))) +
    ' regs=' + HEX[8] + '(?:,' + HEX[8] + '){12} seal=' + HEX[8] + ')')
EVENTS = {}
for _family in ('QE2', 'QE3', 'QJ3'):
    for _index in range(8):
        _base = _family + ' i=' + format(_index, '02X')
        _payload = fields_pattern((('t',8),('event',2),('a',2),('b',4)))
        if _family != 'QE2':
            _payload += fields_pattern((('pc',8),('origin',2),('source',2),('cmd',2),('conn',2)))
        # Only early diag2 documentation described invalid entries without seq.
        _invalid_seq = '(?: seq=' + HEX[2] + ')?' if _family == 'QE2' else ' seq=' + HEX[2]
        EVENTS[_family, _index] = re.compile(
            _base + '(?:' + _invalid_seq + ' valid=00| seq=' + HEX[2] +
            ' valid=01' + _payload + ')')


def register_reply(command, line):
    match = re.fullmatch(command + r'\s+=\s+(' + HEX[2] + r')\s+/\s+([0-9]{1,3})', line)
    return match is not None and int(match[1],16) == int(match[2])


def journal_supported(version):
    # Explicit capabilities take precedence over historical build-name guesses.
    return ('(Incident journal: 1)' in version or
            ('-radio-diag4' in version and '(Diagnostics: 4)' not in version))


class ConsoleDisconnected(ConnectionError):
    """Only network failures, never disk/fsync errors, are retryable."""


class CaptureDeadline(Exception):
    """The original session budget expired, not a network retry condition."""


def validate(expected_mac, duration, interval):
    if not MAC.fullmatch(expected_mac.upper()):
        raise ValueError('Invalid expected MAC identity')
    if (type(duration) is not int or type(interval) is not int or
            not 0 <= duration <= MAX_DURATION or not 5 <= interval <= 300):
        raise ValueError('Capture duration/interval out of bounds')


class Console:
    """One outstanding command; retain unread bytes across reply boundaries."""
    def __init__(self, sock, deadline=None):
        self.sock = sock
        self.pending = b''
        self.command = None
        self.deadline = deadline

    def query(self, command, match):
        if command not in COMMANDS and command != 'qs' and not JOURNAL_COMMAND.fullmatch(command):
            raise ValueError('Command not in read-only allowlist')
        if self.deadline is not None and time.monotonic() >= self.deadline:
            raise CaptureDeadline()
        self.command = command
        deadline = time.monotonic() + 5
        if self.deadline is not None:
            deadline = min(deadline, self.deadline)
        try:
            if hasattr(self.sock, 'settimeout'):
                self.sock.settimeout(max(0.001, deadline-time.monotonic()))
            self.sock.sendall((command + '\n').encode('ascii'))
        except OSError as exc:
            if self.deadline is not None and time.monotonic() >= self.deadline:
                raise CaptureDeadline() from exc
            raise ConsoleDisconnected('Console send failed') from exc
        received = len(self.pending)
        while time.monotonic() < deadline:
            while b'\n' in self.pending:
                raw, self.pending = self.pending.split(b'\n', 1)
                try:
                    line = raw.decode('ascii').replace('\r', '')
                except UnicodeDecodeError as exc:
                    raise ValueError('Non-ASCII console protocol') from exc
                if match(line):
                    return line
                # Unrelated RF messages/echoes are normal; a malformed reply
                # carrying this response family is not a transient timeout.
                family = {'V': 'V ', 'Rim': None, 't': None,
                          'qd': 'QD', 'ql': 'QL', 'qx': 'QX', 'qg': 'QG', 'qs': 'QS', 'qr': 'QR'}.get(command)
                if command.startswith('qh'):
                    family = 'QH'
                if command.startswith(('qe', 'qj')):
                    family = 'QE' if command.startswith('qe') else 'QJ'
                if command.startswith('C'):
                    family = command
                if family and line.startswith(family):
                    raise ValueError('Malformed console response')
            try:
                if hasattr(self.sock, 'settimeout'):
                    self.sock.settimeout(max(0.001, deadline-time.monotonic()))
                part = self.sock.recv(4096)
            except OSError as exc:
                if self.deadline is not None and time.monotonic() >= self.deadline:
                    raise CaptureDeadline() from exc
                raise ConsoleDisconnected('Console receive failed') from exc
            if not part:
                raise ConsoleDisconnected('Cube closed console')
            received += len(part)
            if received > 32768:
                raise ValueError('Console reply exceeded capture bound')
            self.pending += part
        if self.deadline is not None and time.monotonic() >= self.deadline:
            raise CaptureDeadline()
        raise ConsoleDisconnected('No matching console reply: ' + command)


def query(sock, command, match):
    """Compatibility helper for a standalone query; sessions use Console."""
    return Console(sock).query(command, match)


class CaptureOutput:
    """Hard byte cap with space reserved for one durable terminal error."""
    def __init__(self, output, max_bytes=MAX_BYTES):
        if type(max_bytes) is not int or not 1024 <= max_bytes <= MAX_BYTES:
            raise ValueError('Capture size bound must be 1024..33554432 bytes')
        self.output = output
        self.max_bytes = max_bytes
        self.written = 0
        self.stopped = False
        # Every key requires a durable output record; MAX_BYTES bounds growth.
        self.incident_ids = set()

    def write(self, record, terminal=False):
        if self.stopped:
            raise ValueError('Capture size limit reached')
        record = dict(record, utc=datetime.now(timezone.utc).isoformat())
        line = json.dumps(record) + '\n'
        size = len(line.encode('utf-8'))
        limit = self.max_bytes if terminal else self.max_bytes - 512
        if self.written + size > limit:
            if not terminal:
                self.write({'error': 'size_limit', 'stage': 'output'}, terminal=True)
            self.stopped = True
            raise ValueError('Capture size limit reached')
        self.output.write(line)
        self.written += size
        self.output.flush()
        try:
            descriptor = self.output.fileno()
        except (AttributeError, io.UnsupportedOperation):
            return  # In-memory callers have no disk to sync.
        os.fsync(descriptor)

    def error(self, stage, exc, **fields):
        # Do not expose unverified response/identity or connection details.
        self.write(dict(stage=stage, error=type(exc).__name__, **fields))


def collect(sock, expected_mac, output, duration, interval, max_bytes=MAX_BYTES,
            *, deadline=None, connection=None):
    expected_mac = expected_mac.upper()
    validate(expected_mac, duration, interval)
    sink = output if isinstance(output, CaptureOutput) else CaptureOutput(output, max_bytes)
    bounded_deadline = deadline is not None
    console = Console(sock, deadline=deadline)
    try:
        version = console.query('V', lambda line: line.startswith('V ') and 'CUBe' in line)
        actual = console.query('Rim', lambda line: MAC.fullmatch(line.upper()))
        if actual.upper() != expected_mac:
            raise ValueError('Cube MAC identity mismatch; stopped before sampling')
    except CaptureDeadline:
        sink.write({'event': 'deadline', 'stage': 'identity', 'connection': connection})
        return
    except (OSError, ValueError) as exc:
        sink.error('identity', exc, command=console.command, connection=connection)
        raise
    diagnostic = '-radio-diag' in version or '(Diagnostics: 4)' in version
    diag4 = '-radio-diag4' in version or '(Diagnostics: 4)' in version
    journal = journal_supported(version)
    diag3 = '-radio-diag3' in version or diag4
    extended = '-radio-diag2' in version or diag3
    print('Capture mode:', 'radio diagnostic v4 (durable incident journal)' if journal else
          'radio diagnostic v4 (RAM observation)' if diag4 else
          'radio diagnostic v3 (frozen provenance)' if diag3 else
          'radio diagnostic v2 (11 read-only q queries)' if extended else
          'radio diagnostic (qd enabled)' if diagnostic else
          'baseline only (no -radio-diag version marker; qd omitted)', flush=True)
    sink.write({'version': version, 'mac': actual, 'diagnostic': diagnostic,
                'extended_diagnostic': extended, 'diag3': diag3, 'diag4': diag4, 'journal': journal,
                'connection': connection})
    if deadline is None:
        deadline = time.monotonic() + duration
    frozen_key = None
    previous_ticks = None
    journal_slots = {}
    while True:
        if bounded_deadline and time.monotonic() >= deadline:
            return
        record = {} if connection is None else {'connection': connection}
        try:
            record['ticks'] = console.query('t', lambda line: re.fullmatch('[0-9A-Fa-f]{8}', line))
            ticks = int(record['ticks'], 16)
            if previous_ticks is not None and ticks < previous_ticks:
                frozen_key = None
                journal_slots.clear()
            previous_ticks = ticks
            for command in ('C35', 'C3A', 'C3B'):
                record[command] = console.query(command, lambda line, cmd=command: register_reply(cmd,line))
            if diagnostic:
                record['qd'] = console.query('qd', QD.fullmatch)
            if extended:
                record['ql'] = console.query('ql', QL.fullmatch)
                for index in range(8):
                    command = 'qe' + str(index)
                    record[command] = console.query(command, EVENTS['QE3' if diag3 else 'QE2',index].fullmatch)
                if diag3:
                    record['qg'] = console.query('qg', lambda line: QG.fullmatch(line))
                    fields = QG.fullmatch(record['qg']).groups()
                    key = fields[:5]
                    frozen_count = int(fields[4],16)
                    if fields[0] == '02' and frozen_count == 0:
                        raise ValueError('Frozen frame has no events')
                    if fields[0] == '02' and key != frozen_key:
                        for index in range(8):
                            command = 'qj' + str(index)
                            record[command] = console.query(command, EVENTS['QJ3',index].fullmatch)
                            event = dict(field.split('=',1) for field in record[command].split()[1:])
                            if (int(event['seq'],16) != int(fields[3],16) or
                                    int(event['valid'],16) != int(index < frozen_count)):
                                raise ValueError('Frozen event disagrees with latch snapshot')
                        frozen_key = key
                    elif fields[0] != '02':
                        frozen_key = None
                record['qx'] = console.query('qx', QX.fullmatch)
                if journal:
                    collect_journal(console, sink, record, journal_slots, (expected_mac, version))
        except CaptureDeadline:
            record.update(event='deadline', stage='sample', command=console.command)
            sink.write(record)
            return
        except (OSError, ValueError) as exc:
            record.update(error=type(exc).__name__, stage='sample', command=console.command)
            sink.write(record)
            raise
        sink.write(record)
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return
        time.sleep(min(interval, remaining))


def run_capture(host, port, expected_mac, output, duration=60, interval=10,
                max_bytes=MAX_BYTES, *, connector=None):
    """Reconnect within one original deadline and one durable output budget.

    duration=0 is one connection and one sample, never retried. That explicit
    one-shot has no session wall-time budget; connect and each query have a 5s
    timeout, and all replies/output retain their byte bounds.
    """
    validate(expected_mac, duration, interval)
    if type(port) is not int or not 1 <= port <= 65535:
        raise ValueError('Invalid port')
    sink = CaptureOutput(output, max_bytes)
    connector = connector or socket.create_connection
    deadline = time.monotonic() + duration
    attempt = 0
    delay = 5
    while attempt == 0 or time.monotonic() < deadline:
        attempt += 1
        sink.write({'event': 'connect' if attempt == 1 else 'reconnect', 'connection': attempt})
        try:
            sock = connector((host, port), timeout=5 if duration == 0 else
                             max(0.001, min(5, deadline-time.monotonic())))
        except OSError as exc:
            sink.error('connect', exc, connection=attempt)
            if duration == 0:
                raise
        else:
            try:
                collect(sock, expected_mac, sink, duration, interval,
                        deadline=None if duration == 0 else deadline, connection=attempt)
                return
            except ConsoleDisconnected as exc:
                sink.write({'event': 'disconnect', 'connection': attempt,
                            'error': type(exc).__name__})
                if duration == 0:
                    raise
            finally:
                sock.close()
        if duration == 0:
            return
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return
        wait = min(delay, remaining)
        sink.write({'event': 'retry_wait', 'connection': attempt, 'seconds': wait})
        time.sleep(wait)
        delay = min(delay * 2, 60)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', required=True)
    parser.add_argument('--expect-mac', required=True)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--port', type=int, default=2323)
    parser.add_argument('--duration', type=int, default=60,
                        help='Seconds (default 60); 0 = one sample/no retries, 5s per query')
    parser.add_argument('--interval', type=int, default=10)
    parser.add_argument('--max-bytes', type=int, default=MAX_BYTES,
                        help='Stop at this session file limit (1024..33554432 bytes)')
    args = parser.parse_args()
    if not MAC.fullmatch(args.expect_mac.upper()) or not 1 <= args.port <= 65535:
        parser.error('Invalid MAC or port')
    if not 0 <= args.duration <= MAX_DURATION or not 5 <= args.interval <= 300:
        parser.error('Duration must be 0..259200 seconds; interval 5..300 seconds')
    if not 1024 <= args.max_bytes <= MAX_BYTES:
        parser.error('Size must be 1024..33554432 bytes')
    with args.out.open('x', encoding='utf-8', newline='\n') as output:
        run_capture(args.host, args.port, args.expect_mac, output,
                    args.duration, args.interval, args.max_bytes)
    print('Capture saved:', args.out)


if __name__ == '__main__':
    main()
