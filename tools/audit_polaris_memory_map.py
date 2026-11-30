#!/usr/bin/env python3
"""Check pinned memory-register units/routes; not a physical read qualification."""
import argparse,hashlib,json,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--source-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parent.parent
v=json.loads((r/'docs/POLARIS_MEMORY_MAP_REVIEW.json').read_text())
for s in v['sources']:
 assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
for field in v['fields']:
 source='\n'.join((a.source_dir/s['file']).read_text() for s in v['sources'] if s['file'].endswith('_d.h'))
 m=re.search(r'^#define\s+mm'+field['name']+r'\s+(0x[0-9a-fA-F]+)',source,re.M)
 assert m and int(m[1],16)==field['dword'] and field['byte']==field['dword']*4
 assert field['page']==field['byte']&~0xFFF
t=(a.source_dir/'gmc_v8_0.c').read_text()
assert 'tmp = RREG32(mmCONFIG_MEMSIZE);' in t
assert 'adev->gmc.mc_vram_size = tmp * 1024ULL * 1024ULL;' in t
assert 'if (tmp & 0xffff0000)' in t and 'tmp &= 0xffff;' in t
assert 'base = RREG32(mmMC_VM_FB_LOCATION) & 0xFFFF;' in t and 'base <<= 24;' in t
assert 'WREG32(mmHDP_NONSURFACE_BASE, (adev->gmc.vram_start >> 8));' in t
assert re.search(r'if \(adev->flags & AMD_IS_APU\) \{\s*u64 tmp = RREG32\(mmMC_VM_FB_OFFSET\);\s*tmp <<= 22;',t)
h=(r/'kernel/polaris_memory_map.h').read_text()
for name,value in [('POLARIS_MEMORY_FIELDS',4),('POLARIS_MEMORY_SAMPLES',8),('POLARIS_MEMORY_SIZE_BYTE',0x5428),('POLARIS_MEMORY_FB_OFFSET_BYTE',0x2068)]:
 m=re.search(r'#define\s+'+name+r'\s+(0x[0-9A-Fa-f]+|\d+)U',h);assert m and int(m[1],0)==value,name
decoder=(r/'kernel/polaris_memory_map.c').read_text()
assert 's[POLARIS_MEMORY_SIZE]&0xFFFF0000U' in decoder and 'bytes!=end-start' in decoder
assert 'raw_fb_offset=s[POLARIS_MEMORY_FB_OFFSET]' in decoder and '<<22' not in decoder
controller=(r/'kernel/polaris_link_capture.c').read_text()
assert 'i<POLARIS_MEMORY_SAMPLES' in controller and 'i%POLARIS_MEMORY_FIELDS' in controller
assert 'NO FREE-VRAM, OWNED-ARENA, ALLOCATION OR RELEASE AUTHORITY.' in controller
assert v['physical_read_plan']['maximum_load_attempts']==8
print('PINNED POLARIS MEMORY MAP AUDIT: PASS;four source hashes/register routes;MiB and MC/HDP units;APU-only offset stays raw;strict refusal;no allocation or physical safety proof')
