#!/usr/bin/env python3
"""Retrieve the validated joint inventory from kernel RAM, without GPU access.

Enter the kernel monitor first. Only polaris-inventory-data commands are sent.
Each failed response is preserved; at most three attempts per RAM query. A final
binary is created only after both metadata checks and all chunk/record CRCs pass.
"""
import argparse
import binascii
import hashlib
import json
from pathlib import Path
import re
import struct
from polaris_surface_export import Connection as SurfaceConnection

WORDS, CHUNKS, CHUNK_WORDS = 342, 22, 16
META = re.compile(rb'^POLARIS_INVENTORY_DATA V1 WORDS=(\d+) CHUNKS=(\d+) CRC32=0x([0-9A-Fa-f]{1,8}) STATE=VALIDATED\r?$', re.M)
FRAME = re.compile(rb'^POLARIS_INVENTORY_CHUNK V1 INDEX=(\d+) WORDS=(\d+) RECORD_CRC32=0x([0-9A-Fa-f]{1,8}) CRC32=0x([0-9A-Fa-f]{1,8})\r?\nDATA=([0-9A-F]{1,128})\r?\nEND_POLARIS_INVENTORY_CHUNK\r?$', re.M)


def metadata(raw):
    matches = META.findall(raw)
    if len(matches) != 1 or raw.count(b'POLARIS_INVENTORY_DATA V1 ') != 1:
        raise ValueError('missing or ambiguous retained metadata')
    words, chunks, crc = matches[0]
    if (int(words), int(chunks)) != (WORDS, CHUNKS):
        raise ValueError('unsupported retained record dimensions')
    return int(crc, 16)


def chunk(raw, index, record_crc):
    if not 0 <= index < CHUNKS:
        raise ValueError('chunk index out of range')
    matches = FRAME.findall(raw)
    if len(matches) != 1 or raw.count(b'POLARIS_INVENTORY_CHUNK V1 ') != 1:
        raise ValueError('missing, truncated or ambiguous chunk')
    n, count, record, checksum, data = matches[0]
    expected = min(CHUNK_WORDS, WORDS - index*CHUNK_WORDS)
    if (int(n), int(count), int(record, 16), len(data)) != (index, expected, record_crc, expected*8):
        raise ValueError('chunk identity/dimensions/record CRC mismatch')
    packed = struct.pack('<' + str(expected) + 'I', *(int(data[i:i+8], 16) for i in range(0, len(data), 8)))
    if binascii.crc32(struct.pack('<III', index, expected, record_crc) + packed) != int(checksum, 16):
        raise ValueError('chunk CRC mismatch')
    return packed


def export(request, output, attempts=3):
    """request(command) returns raw bytes; never requests capture/reset/reboot."""
    if attempts not in range(1, 4):
        raise ValueError('attempt limit must be 1..3')
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    journal = []

    def get(command, parse):
        for attempt in range(attempts):
            number = len(journal)
            entry = {'command': command, 'attempt': attempt + 1}
            (output / f'{number:03d}.tx').write_bytes((command + '\n').encode('ascii'))
            try:
                raw = request(command)
                (output / f'{number:03d}.rx').write_bytes(raw)
                entry['received_bytes'] = len(raw)
                value = parse(raw)
            except (ValueError, OSError) as error:
                entry['error'] = str(error)
                journal.append(entry)
                (output / 'attempts.json').write_text(json.dumps(journal, indent=2) + '\n')
                continue
            entry['verified'] = True
            journal.append(entry)
            (output / 'attempts.json').write_text(json.dumps(journal, indent=2) + '\n')
            return value
        raise ValueError(f'RAM query exhausted {attempts} attempts: {command}')

    try:
        crc = get('polaris-inventory-data', metadata)
        raw = b''.join(get(f'polaris-inventory-data {n}', lambda response, n=n: chunk(response, n, crc)) for n in range(CHUNKS))
        final_crc = get('polaris-inventory-data', metadata)
        if final_crc != crc or binascii.crc32(raw) != crc or len(raw) != WORDS*4:
            raise ValueError('whole record CRC/dimensions/metadata changed')
        result = {'result': 'PASS_CHECKED_RETAINED_JOINT_RAM_SNAPSHOT', 'format': '342 little-endian uint32 words',
                  'bytes': len(raw), 'crc32': f'{crc:08x}', 'sha256': hashlib.sha256(raw).hexdigest(),
                  'queries': len(journal), 'gpu_reads_requested': 0, 'reconstructed_words': 0,
                  'limits': 'Diagnostic bytes only; CRC32 is not authentication, ownership, completion or an atomic snapshot.'}
        (output / 'joint-inventory.bin').write_bytes(raw)
        (output / 'verified.json').write_text(json.dumps(result, indent=2) + '\n')
        return result
    except Exception as error:
        (output / 'failure.json').write_text(json.dumps({'error': str(error), 'queries': len(journal)}, indent=2) + '\n')
        raise


class Connection(SurfaceConnection):
    COMMAND = re.compile(r'polaris-inventory-data(?: (?:[0-9]|1[0-9]|2[01]))?')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    endpoint = parser.add_mutually_exclusive_group(required=True)
    endpoint.add_argument('--port')
    endpoint.add_argument('--tcp-port', type=int)
    parser.add_argument('--tcp-host', default='127.0.0.1')
    parser.add_argument('--timeout', type=float, default=3)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    if not 0 < args.timeout <= 30 or (args.tcp_port is not None and not 0 < args.tcp_port < 65536):
        parser.error('invalid timeout or TCP port')
    if args.output.exists():
        parser.error('output directory already exists')
    connection = Connection(args)
    try:
        print(json.dumps(export(connection.request, args.output), indent=2))
    finally:
        connection.io.close()


if __name__ == '__main__':
    main()
