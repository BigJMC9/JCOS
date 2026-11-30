#!/usr/bin/env python3
"""Audit pinned GFX8/SDMA3 snapshot routes;not physical safety proof."""
import argparse,hashlib,json,re,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--source-dir',type=Path,required=True)
p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path)
a=p.parse_args();r=Path(__file__).resolve().parent.parent
v=json.loads((r/'docs/POLARIS_ENGINE_REVIEW.json').read_text())
for s in v['sources']:
 assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
headers='\n'.join((a.source_dir/n).read_text() for n in ['gfx_8_0_d.h','oss_3_0_d.h'])
for f in v['fields']:
 m=re.search(r'^#define\s+mm'+f['name']+r'\s+(0x[0-9a-fA-F]+)',headers,re.M)
 assert m and int(m[1],16)==f['dword'] and f['byte']==f['dword']*4 and f['page']==(f['byte']&~4095),f
masks='\n'.join((a.source_dir/n).read_text() for n in ['gfx_8_0_sh_mask.h','oss_3_0_sh_mask.h'])
def mask(n):
 m=re.search(r'^#define\s+'+n+r'\s+(0x[0-9a-fA-F]+)',masks,re.M)
 assert m,n;return int(m[1],16)
assert mask('CP_ME_CNTL__ME_HALT_MASK')|mask('CP_ME_CNTL__PFP_HALT_MASK')|mask('CP_ME_CNTL__CE_HALT_MASK')==0x15000000
assert mask('CP_MEC_CNTL__MEC_ME1_HALT_MASK')|mask('CP_MEC_CNTL__MEC_ME2_HALT_MASK')==0x50000000
assert mask('GRBM_STATUS__GUI_ACTIVE_MASK')==0x80000000
assert mask('SRBM_STATUS2__SDMA_BUSY_MASK')|mask('SRBM_STATUS2__SDMA1_BUSY_MASK')==0x60
for n in ['SDMA0_F32_CNTL__HALT_MASK','SDMA1_F32_CNTL__HALT_MASK','RLC_CNTL__RLC_ENABLE_F32_MASK']:
 assert mask(n)==1
src=(a.source_dir/'gfx_v8_0.c').read_text();sdma=(a.source_dir/'sdma_v3_0.c').read_text()
for t in ['RREG32(mmGRBM_STATUS)','RREG32(mmGRBM_STATUS2) != 0x8','RREG32(mmCP_ME_CNTL)','RREG32(mmRLC_CNTL)','WREG32(mmCP_MEC_CNTL,']:
 assert t in src,t
for t in ['RREG32(mmSRBM_STATUS2)','RREG32(mmSDMA0_F32_CNTL + sdma_offsets[i])','SRBM_STATUS2__SDMA_BUSY_MASK','SRBM_STATUS2__SDMA1_BUSY_MASK']:
 assert t in sdma,t
with tempfile.TemporaryDirectory(prefix='polaris-engine-') as d:
 d=Path(d);c=d/'routes.c';e=d/'routes.exe'
 c.write_text('#include <stdio.h>\n#include "polaris_engine.h"\nint main(void){for(u32 f=0;f<POLARIS_ENGINE_FIELDS;++f){u32 o=0;if(!polaris_engine_offset(f,0x40000,&o))return 1;printf("%u %u\\n",f,o);}for(u32 i=0;i<POLARIS_ENGINE_PAGES;++i){u32 o=0;if(!polaris_engine_page(i,&o))return 1;printf("%u %u\\n",i,o);}return 0;}\n')
 subprocess.run([a.cc,'-std=c11','-O2','-ffunction-sections','-fdata-sections','-Ikernel','-Iinclude',str(c),'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c','-Wl,--gc-sections','-o',str(e)],cwd=r,check=True)
 rows=[tuple(map(int,n.split())) for n in subprocess.check_output([str(e)],text=True).splitlines()]
 assert rows==[(f['field'],f['byte']) for f in v['fields']]+list(enumerate(v['pages'])),rows
c=(r/'kernel/polaris_link_capture.c').read_text()
c=c[c.index('void polaris_engine_capture('):c.index('void polaris_reservation_capture(')]
for t in ['if(attempted)','attempted=true','i<POLARIS_ENGINE_LOADS','polaris_engine_memory_prefix','polaris_engine_vm_prefix','polaris_mmio_prepare_engine','admitted(start,frequency)','bool cleaned=release()','!captured || !cleaned','aperture.flags==after.flags']:
 assert t in c,t
assert c.index('bool cleaned=release()')<c.index('polaris_engine_decode(')
for t in ['store32','rebind_write','dp_write','vtotal_write','vram_read','vram_write']:
 assert t not in c,t
pure=(r/'kernel/polaris_engine.c').read_text()
for t in ['0x80000000U','s[1]==8U','0x60U','0x15000000U','0x50000000U','out->changed_mask|=1U<<f']:
 assert t in pure,t
assert v['physical_read_plan']['maximum_load_attempts']==86 and not v['new_gpu_stores']
print('PINNED POLARIS ENGINE AUDIT: PASS;six source hashes;eight compiled offsets/four pages;halt and idle masks/source conditions;86 finite reads;no stop/reset/write or completion/ownership proof')
