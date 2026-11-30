#!/usr/bin/env python3
"""Verify pinned ATOM memory-declaration facts;not allocation or hardware proof."""
import argparse,hashlib,json,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--source-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parent.parent;v=json.loads((r/'docs/POLARIS_MEMORY_REVIEW.json').read_text())
for s in v['sources']:
 assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
raw=(a.source_dir/'atombios.h').read_text();text=re.sub(r'/\*.*?\*/|//[^\n]*','',raw,flags=re.S)
def block(name):
 m=re.search(r'typedef\s+struct\s+_'+name+r'\s*\{(.*?)\}\s*'+name+r'\s*;',text,re.S);assert m,name
 return m[1]
master=re.findall(r'USHORT\s+(\w+)\s*;',block('ATOM_MASTER_LIST_OF_DATA_TABLES'))
assert master[11]=='VRAM_UsageByFirmware' and v['facts']['master_memory_entry']==11
fields=re.findall(r'(ULONG|USHORT)\s+(\w+)\s*;',block('ATOM_FIRMWARE_VRAM_RESERVE_INFO_V1_5'))
assert fields==[('ULONG','ulStartAddrUsedByFirmware'),('USHORT','usFirmwareUseInKb'),('USHORT','usFBUsedByDrvInKb')]
assert 'ATOM_COMMON_TABLE_HEADER' in block('ATOM_VRAM_USAGE_BY_FIRMWARE_V1_5')
assert 'ATOM_MAX_FIRMWARE_VRAM_USAGE_INFO' in block('ATOM_VRAM_USAGE_BY_FIRMWARE_V1_5')
for name,value in [('ATOM_MAX_FIRMWARE_VRAM_USAGE_INFO',1),('ATOM_VRAM_OPERATION_FLAGS_SHIFT',30),('ATOM_VRAM_BLOCK_NEEDS_RESERVATION',0),('ATOM_VRAM_BLOCK_NEEDS_NO_RESERVATION',1),('ATOM_VRAM_BLOCK_SRIOV_MSG_SHARE_RESERVATION',2)]:
 m=re.search(r'^\s*#define\s+'+name+r'\s+(0x[0-9A-Fa-f]+|\d+)',text,re.M);assert m and int(m[1],0)==value,name
assert re.search(r'#define\s+ATOM_VRAM_OPERATION_FLAGS_MASK\s+0xC0000000L',text)
assert 'at running time' in raw.replace('\n',' ') or 'at running time.' in raw.replace('\n',' ')
assert 'KB aligned instead of byte aligend' in raw and 'change verion to 1.5' in raw
consumer=(a.source_dir/'amdgpu_atombios.c').read_text()
assert 'GetIndexIntoMasterTable(DATA, VRAM_UsageByFirmware)' in consumer
assert '(~ATOM_VRAM_OPERATION_FLAGS_MASK)) << 10' in consumer and 'usFirmwareUseInKb) * 1024' in consumer
f=v['facts'];assert (f['table_bytes'],f['record_bytes'],f['start_offset'],f['firmware_kb_offset'],f['driver_kb_offset'],f['kb_bytes'])==(12,8,4,8,10,1024)
header=(r/'include/polaris_rom_protocol.h').read_text();assert '#define POLARIS_ROM_VERSION 5U' in header and '#define POLARIS_ROM_MEMORY_WORDS 5U' in header
kernel=(r/'kernel/polaris_rom.c').read_text();assert 'polaris_rom_memory_report_valid(&values[POLARIS_ROM_MEMORY_BASE]' in kernel
assert 'NO FREE-VRAM, OWNED-ARENA, ALLOCATION OR RELEASE AUTHORITY.' in kernel
print('PINNED POLARIS MEMORY AUDIT: PASS;two source hashes,entry11,12-byte1.5 layout,KB units,flag mask/enums,protocol5,independent receiver check;no allocation/hardware proof')
