"""Decode an exact 80-byte CUBe diagnostic RAM record; no hardware access."""
import argparse
import json
from pathlib import Path
import struct


def decode(data):
    if len(data) != 80:
        raise ValueError('Expected exactly 80 bytes from cube_diag_crash')
    words = struct.unpack('<20I', data)
    kind = words[18]
    if kind not in (1, 2, 3) or words[15] & 31 != (27 if kind == 1 else 23):
        raise ValueError('Invalid fault kind or exception CPU mode')
    seal = 0x43524432
    for word in words[:19]:
        seal ^= word
    if seal != words[19]:
        raise ValueError('Invalid record seal; partial or overwritten RAM')
    # ARM7 exception LR adjustments, not Cortex-M stacked-PC conventions.
    correction = (2 if words[14] & 0x20 else 4) if kind == 1 else 4 if kind == 2 else 8
    fmt = lambda value: f'0x{value:08X}'
    return {
        'kind': {1: 'undefined_instruction', 2: 'prefetch_abort', 3: 'data_abort'}[kind],
        'instruction_address': fmt((words[13] - correction) & 0xffffffff),
        'fault_lr': fmt(words[13]), 'spsr': fmt(words[14]), 'cpsr': fmt(words[15]),
        'interrupted_sp': None if words[16] == 0xffffffff else fmt(words[16]),
        'interrupted_lr': None if words[17] == 0xffffffff else fmt(words[17]),
        'registers': {f'r{i}': fmt(value) for i, value in enumerate(words[:13])},
        'note': 'Integrity-valid candidate only; match exact ELF/build. Recovery may overwrite RAM. '
                'r8-r12 are exception-visible bank, not interrupted FIQ bank. No reset or power-loss retention guarantee.',
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dump', type=Path, help='Private 80-byte RAM dump from symbol cube_diag_crash')
    args = parser.parse_args()
    with args.dump.open('rb') as stream:
        data = stream.read(81)
    print(json.dumps(decode(data), indent=2))


if __name__ == '__main__':
    main()
