#!/usr/bin/env python3
"""Verify retained RAM snapshots and loss-detecting host retrieval; no hardware."""
import argparse
import binascii
import json
import os
from pathlib import Path
import struct
import subprocess
import socket
import tempfile
import threading
from types import SimpleNamespace
from polaris_surface_export import export, Connection, WORDS

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests/surface-record'))
a=p.parse_args();root=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('surface-record'+('.exe' if os.name=='nt' else ''))
exports=Path(tempfile.mkdtemp(prefix='transfers-',dir=out))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
    'tools/tests/polaris_surface_record_test.c','kernel/tests/polaris_surface_record_test.c',
    'kernel/polaris_surface_record.c','kernel/lib.c','-o',str(exe)],cwd=root,check=True)
raw=struct.pack('<272I',*(0x10203040+n for n in range(WORDS)));crc=binascii.crc32(raw)
for line in subprocess.check_output([str(exe)],text=True).splitlines():
    n,c,chunk_crc=line.split();n=int(n)
    assert int(c,16)==crc
    assert int(chunk_crc,16)==binascii.crc32(struct.pack('<III',n,16,crc)+raw[n*64:(n+1)*64])

def fixture(command):
    if command=='polaris-surfaces-data':return f'POLARIS_SURFACE_DATA V1 WORDS=272 CHUNKS=17 CRC32=0x{crc:X} STATE=VALIDATED\r\nJA:/> '.encode()
    n=int(command.split()[1]);payload=raw[n*64:(n+1)*64]
    checksum=binascii.crc32(struct.pack('<III',n,16,crc)+payload)
    text=''.join(f'{word:08X}' for word in struct.unpack('<16I',payload))
    return f'POLARIS_SURFACE_CHUNK V1 INDEX={n} WORDS=16 RECORD_CRC32=0x{crc:X} CRC32=0x{checksum:X}\r\nDATA={text}\r\nEND_POLARIS_SURFACE_CHUNK\r\nJA:/> '.encode()

for case in ['normal','drop','truncate','bitflip','wrong-index','duplicate','exhaust','empty','changed-metadata']:
    target=exports/('export-'+case)
    counts={};sent=[]
    def request(command):
        sent.append(command);counts[command]=counts.get(command,0)+1
        response=fixture(command)
        if case=='empty':return b'NO VALIDATED RETAINED CAPTURE\r\nJA:/> '
        if case=='changed-metadata' and command=='polaris-surfaces-data' and counts[command]>1:return response.replace(f'0x{crc:X}'.encode(),b'0x0')
        if command=='polaris-surfaces-data 2' and (counts[command]==1 or case=='exhaust'):
            if case in ['drop','exhaust']:return b''
            if case=='truncate':return response[:80]
            if case=='bitflip':return response.replace(b'DATA=10203060',b'DATA=10203061')
            if case=='wrong-index':return response.replace(b'INDEX=2 ',b'INDEX=3 ')
            if case=='duplicate':return response+response
        return response
    failed=case in ['exhaust','empty','changed-metadata']
    try:
        result=export(request,target)
    except ValueError:
        assert failed,case
        assert not (target/'surface-snapshot.bin').exists()
        assert (target/'failure.json').exists()
    else:
        assert not failed,case
        assert (target/'surface-snapshot.bin').read_bytes()==raw
        assert result['queries']==(19 if case=='normal' else 20)
    assert all(cmd=='polaris-surfaces-data' or cmd.startswith('polaris-surfaces-data ') for cmd in sent)
    assert max(counts.values())<=3
    before=(target/'attempts.json').read_bytes()
    try:export(request,target)
    except FileExistsError:pass
    else:raise AssertionError('replaced existing output')
    assert before==(target/'attempts.json').read_bytes()
with socket.socket() as listener:
    listener.bind(('127.0.0.1',0));listener.listen();listener.settimeout(10)
    server_errors=[]
    def serve():
        try:
            with listener.accept()[0] as peer:
                peer.settimeout(10)
                pending=b''
                for _ in range(19):
                    while b'\n' not in pending:
                        part=peer.recv(128)
                        if not part:raise EOFError('client closed mid-request')
                        pending+=part
                    command,pending=pending.split(b'\n',1)
                    response=fixture(command.decode('ascii'))
                    for n in range(0,len(response),7):peer.sendall(response[n:n+7])
        except Exception as error:server_errors.append(error)
    server=threading.Thread(target=serve);server.start()
    client=Connection(SimpleNamespace(port=None,tcp_host='127.0.0.1',tcp_port=listener.getsockname()[1],timeout=2))
    try:
        export(client.request,exports/'tcp-fragments')
        try:client.request('polaris-surfaces')
        except ValueError:pass
        else:raise AssertionError('GPU capture command admitted')
    finally:client.io.close()
    server.join(10);assert not server.is_alive() and not server_errors,server_errors
print('POLARIS SURFACE RECORD HOST: PASS;production CRC/chunks/immutability/corruption;independent Python CRC;loss/truncation/bitflip/identity/duplicate/bounded retry/metadata drift/no replacement;RAM queries only')
