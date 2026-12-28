"""Independent CRC oracle and damaged-transfer tests for joint RAM export."""
import binascii
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import threading
from types import SimpleNamespace
from polaris_inventory_export import export, Connection, chunk, WORDS


def run(exe, output):
    output = Path(tempfile.mkdtemp(prefix='joint-transfers-', dir=output))
    raw = struct.pack('<342I', *range(WORDS)); crc = binascii.crc32(raw)
    rows = subprocess.check_output([str(exe), '--record'], text=True).splitlines()
    assert len(rows) == 22 and crc == 0x4BAE6ABF
    for n, row in enumerate(rows):
        index, count, record, checksum = row.split(); count = int(count)
        assert int(index) == n and count == (6 if n == 21 else 16) and int(record, 16) == crc
        assert int(checksum, 16) == binascii.crc32(struct.pack('<III', n, count, crc) + raw[n*64:n*64+count*4])

    def fixture(command):
        if command == 'polaris-inventory-data':
            return f'POLARIS_INVENTORY_DATA V1 WORDS=342 CHUNKS=22 CRC32=0x{crc:X} STATE=VALIDATED\r\nJA:/> '.encode()
        n = int(command.split()[1]); payload = raw[n*64:(n+1)*64]; count = len(payload)//4
        checksum = binascii.crc32(struct.pack('<III', n, count, crc) + payload)
        data = ''.join(f'{word:08X}' for word in struct.unpack('<'+str(count)+'I', payload))
        return f'POLARIS_INVENTORY_CHUNK V1 INDEX={n} WORDS={count} RECORD_CRC32=0x{crc:X} CRC32=0x{checksum:X}\r\nDATA={data}\r\nEND_POLARIS_INVENTORY_CHUNK\r\nJA:/> '.encode()

    cases = ['normal', 'drop', 'truncate', 'bitflip', 'wrong-index', 'wrong-count', 'wrong-record',
             'duplicate', 'exhaust', 'empty', 'changed-metadata', 'wrong-dimensions']
    for case in cases:
        target = output/case; counts = {}; sent = []

        def request(command):
            sent.append(command); counts[command] = counts.get(command, 0)+1
            response = fixture(command)
            if case == 'empty': return b'NO VALIDATED RETAINED CAPTURE\r\nJA:/> '
            if case == 'wrong-dimensions': return response.replace(b'WORDS=342', b'WORDS=272')
            if case == 'changed-metadata' and command == 'polaris-inventory-data' and counts[command] > 1:
                return response.replace(f'0x{crc:X}'.encode(), b'0x0')
            if command == 'polaris-inventory-data 21' and (counts[command] == 1 or case == 'exhaust'):
                if case in ['drop', 'exhaust']: return b''
                if case == 'truncate': return response[:-50]
                if case == 'bitflip': return response.replace(b'DATA=00000150', b'DATA=00000151')
                if case == 'wrong-index': return response.replace(b'INDEX=21', b'INDEX=20')
                if case == 'wrong-count': return response.replace(b'WORDS=6', b'WORDS=16')
                if case == 'wrong-record': return response.replace(f'RECORD_CRC32=0x{crc:X}'.encode(), b'RECORD_CRC32=0x0')
                if case == 'duplicate': return response+response
            return response

        failed = case in ['exhaust', 'empty', 'changed-metadata', 'wrong-dimensions']
        try:
            result = export(request, target)
        except ValueError:
            assert failed, case
            assert not (target/'joint-inventory.bin').exists() and (target/'failure.json').exists()
        else:
            assert not failed and (target/'joint-inventory.bin').read_bytes() == raw, case
            assert result['queries'] == (24 if case == 'normal' else 25)
            assert result['gpu_reads_requested'] == result['reconstructed_words'] == 0
        assert all(Connection.COMMAND.fullmatch(command) for command in sent)
        assert max(counts.values()) <= 3
        before = (target/'attempts.json').read_bytes()
        try: export(request, target)
        except FileExistsError: pass
        else: raise AssertionError('replaced existing evidence')
        assert before == (target/'attempts.json').read_bytes()

    # Every word, including the short final chunk, independently fails its CRC
    # when changed. No decoder equality/reconstruction is used by this exporter.
    for word in range(342):
        index, local = divmod(word, 16); response = fixture(f'polaris-inventory-data {index}')
        before = f'{word:08X}'.encode(); start = response.index(b'DATA=')+5+local*8
        assert response[start:start+8] == before
        damaged = response[:start]+f'{word^1:08X}'.encode()+response[start+8:]
        try: chunk(damaged, index, crc)
        except ValueError: pass
        else: raise AssertionError('corrupted word accepted')

    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0)); listener.listen(); listener.settimeout(10)
        errors = []

        def serve():
            try:
                with listener.accept()[0] as peer:
                    peer.settimeout(10); pending = b''
                    for _ in range(24):
                        while b'\n' not in pending:
                            part = peer.recv(128)
                            if not part: raise EOFError('closed mid-query')
                            pending += part
                        command, pending = pending.split(b'\n', 1)
                        response = fixture(command.decode('ascii'))
                        for n in range(0, len(response), 7): peer.sendall(response[n:n+7])
            except Exception as error: errors.append(error)

        server = threading.Thread(target=serve); server.start()
        connection = Connection(SimpleNamespace(port=None, tcp_host='127.0.0.1', tcp_port=listener.getsockname()[1], timeout=2))
        try:
            export(connection.request, output/'tcp-fragments')
            for bad in ['polaris-inventory', 'polaris-inventory-data 22', 'polaris-inventory-data 01', 'reboot', 'polaris-surfaces-data']:
                try: connection.request(bad)
                except ValueError: pass
                else: raise AssertionError('non-joint-RAM command accepted')
        finally: connection.io.close()
        server.join(10); assert not server.is_alive() and not errors, errors
    print('POLARIS JOINT RAM EXPORT: PASS;22 independently checked chunk CRCs;6-word tail;342 corruptions;12 damaged-transfer cases;bounded RAM retries;fragmented TCP;no GPU commands or reconstruction')
