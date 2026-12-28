#!/usr/bin/env python3
"""Retrieve a validated Polaris surface snapshot from RAM, without GPU reads.

Enter the JA OS kernel monitor first. All transmitted commands are read-only
polaris-surfaces-data queries. A new output directory preserves every attempt,
including failed/corrupt responses. CRC32 detects damage, not authenticity.
"""
import argparse
import binascii
import hashlib
import json
from pathlib import Path
import re
import socket
import struct
import time

WORDS, CHUNKS, CHUNK_WORDS = 272, 17, 16
META = re.compile(rb'^POLARIS_SURFACE_DATA V1 WORDS=(\d+) CHUNKS=(\d+) CRC32=0x([0-9A-Fa-f]{1,8}) STATE=VALIDATED\r?$', re.M)
FRAME = re.compile(rb'^POLARIS_SURFACE_CHUNK V1 INDEX=(\d+) WORDS=(\d+) RECORD_CRC32=0x([0-9A-Fa-f]{1,8}) CRC32=0x([0-9A-Fa-f]{1,8})\r?\nDATA=([0-9A-F]{128})\r?\nEND_POLARIS_SURFACE_CHUNK\r?$', re.M)


def metadata(raw):
    matches = META.findall(raw)
    if len(matches) != 1 or raw.count(b'POLARIS_SURFACE_DATA V1 ') != 1:
        raise ValueError('missing or ambiguous retained metadata')
    words, chunks, crc = matches[0]
    if (int(words), int(chunks)) != (WORDS, CHUNKS):
        raise ValueError('unsupported retained record dimensions')
    return int(crc, 16)


def chunk(raw, index, record_crc):
    matches = FRAME.findall(raw)
    if len(matches) != 1 or raw.count(b'POLARIS_SURFACE_CHUNK V1 ') != 1:
        raise ValueError('missing, truncated or ambiguous chunk')
    n, count, record, checksum, data = matches[0]
    if (int(n), int(count), int(record, 16)) != (index, CHUNK_WORDS, record_crc):
        raise ValueError('chunk identity/dimensions/record CRC mismatch')
    values = [int(data[i:i+8], 16) for i in range(0, len(data), 8)]
    packed = struct.pack('<16I', *values)
    if binascii.crc32(struct.pack('<III', index, CHUNK_WORDS, record_crc) + packed) != int(checksum, 16):
        raise ValueError('chunk CRC mismatch')
    return packed


def export(request, output, attempts=3):
    """request(command) returns raw response bytes; no capture/reboot commands."""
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
                result = parse(raw)
            except (ValueError, OSError) as error:
                entry['error'] = str(error)
                journal.append(entry)
                (output / 'attempts.json').write_text(json.dumps(journal, indent=2) + '\n')
                continue
            entry['verified'] = True
            journal.append(entry)
            (output / 'attempts.json').write_text(json.dumps(journal, indent=2) + '\n')
            return result
        raise ValueError(f'RAM query exhausted {attempts} attempts: {command}')

    try:
        crc = get('polaris-surfaces-data', metadata)
        raw = b''.join(get(f'polaris-surfaces-data {n}', lambda response, n=n: chunk(response, n, crc)) for n in range(CHUNKS))
        final_crc = get('polaris-surfaces-data', metadata)
        if final_crc != crc or binascii.crc32(raw) != crc or len(raw) != WORDS*4:
            raise ValueError('whole record CRC/dimensions/metadata changed')
        result = {'result': 'PASS_CHECKED_RETAINED_RAM_SNAPSHOT', 'format': '272 little-endian uint32 words',
                  'bytes': len(raw), 'crc32': f'{crc:08x}', 'sha256': hashlib.sha256(raw).hexdigest(),
                  'queries': len(journal), 'gpu_reads_requested': 0,
                  'limits': 'Diagnostic bytes only; CRC32 is not authentication, hardware ownership or completion evidence.'}
        # Only a completely validated transfer receives a final .bin artifact.
        (output / 'surface-snapshot.bin').write_bytes(raw)
        (output / 'verified.json').write_text(json.dumps(result, indent=2) + '\n')
        return result
    except Exception as error:
        (output / 'failure.json').write_text(json.dumps({'error': str(error), 'queries': len(journal)}, indent=2) + '\n')
        raise


class Connection:
    COMMAND = re.compile(r'polaris-surfaces-data(?: (?:[0-9]|1[0-6]))?')
    def __init__(self, args):
        self.timeout = args.timeout
        if args.port:
            import serial
            self.io = serial.Serial(args.port, 115200, timeout=0.05, write_timeout=2,
                                    bytesize=8, parity='N', stopbits=1, xonxoff=False, rtscts=False, dsrdtr=False)
            self.io.dtr = self.io.rts = True
            self.read = lambda: self.io.read(4096)
            self.write = self.io.write
        else:
            self.io = socket.create_connection((args.tcp_host, args.tcp_port), timeout=2)
            self.io.settimeout(0.05)
            self.read = lambda: self.io.recv(4096)
            self.write = self.io.sendall

    def request(self, command):
        if not self.COMMAND.fullmatch(command):
            raise ValueError('non-RAM command refused')
        for byte in (command + '\n').encode('ascii'):
            self.write(bytes([byte]))
            # Match the qualified monitor input pacing; wire baud stays 115200.
            time.sleep(0.015)
        deadline, data = time.monotonic() + self.timeout, bytearray()
        while time.monotonic() < deadline and len(data) <= 65536:
            try:
                part = self.read()
            except (TimeoutError, socket.timeout):
                continue
            if part:
                data.extend(part)
                if data.endswith(b'JA:/> '):
                    break
        # Return partial responses too: callers retain them and reject bad frames.
        return bytes(data)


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
    # Refuse occupied output paths before opening a serial connection.
    if args.output.exists():
        parser.error('output directory already exists')
    connection = Connection(args)
    try:
        print(json.dumps(export(connection.request, args.output), indent=2))
    finally:
        connection.io.close()


if __name__ == '__main__':
    main()
