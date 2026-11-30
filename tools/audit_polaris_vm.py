#!/usr/bin/env python3
"""Audit pinned GMC8 configuration routes and the bounded diagnostic surface."""
import argparse,hashlib,json,re,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-dir',type=Path,required=True);p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path);a=p.parse_args()
r=Path(__file__).resolve().parent.parent;v=json.loads((r/'docs/POLARIS_VM_REVIEW.json').read_text())
for s in v['sources']:assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
h=(a.source_dir/'gmc_8_1_d.h').read_text();g=(a.source_dir/'gmc_v8_0.c').read_text()
for f in v['fields']:
 m=re.search(r'^#define\s+mm'+f['name']+r'\s+(0x[0-9a-fA-F]+)',h,re.M)
 assert m and int(m[1],16)==f['dword'] and f['byte']==f['dword']*4 and f['page']==(f['byte']&~4095),f
 if f['field']<9:assert 'mm'+f['name'] in g,f['name']
for token in ['mmVM_CONTEXT0_PAGE_TABLE_BASE_ADDR + i','mmVM_CONTEXT8_PAGE_TABLE_BASE_ADDR + i - 8','adev->gmc.vram_start >> 12','adev->gmc.vram_end >> 12','adev->mem_scratch.gpu_addr >> 12','table_addr >> 12','mmVM_CONTEXT0_CNTL']:
 assert token in g,token
with tempfile.TemporaryDirectory(prefix='polaris-vm-') as d:
 d=Path(d);src=d/'routes.c';exe=d/'routes.exe'
 src.write_text('#include <stdio.h>\n#include "polaris_vm.h"\nint main(void){for(u32 f=0;f<POLARIS_VM_FIELDS;++f){u32 o=0;if(!polaris_vm_offset(f,0x40000,&o))return 1;printf("%u %u\\n",f,o);}return 0;}\n')
 subprocess.run([a.cc,'-std=c11','-O2','-ffunction-sections','-fdata-sections','-Ikernel','-Iinclude',str(src),'kernel/polaris_vm.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c','-Wl,--gc-sections','-o',str(exe)],cwd=r,check=True)
 routes=[tuple(map(int,n.split())) for n in subprocess.check_output([str(exe)],text=True).splitlines()]
 assert routes==[(f['field'],f['byte']) for f in v['fields']],routes
c=(r/'kernel/polaris_link_capture.c').read_text();c=c[c.index('void polaris_vm_capture('):c.index('void polaris_reservation_capture(')]
for t in ['if(attempted)','attempted=true','i<POLARIS_VM_LOADS','polaris_vm_memory_prefix','polaris_vm_prefix','polaris_mmio_prepare_vm','admitted(start,frequency)','bool cleaned=release()','!captured || !cleaned','aperture.flags==after.flags']:
 assert t in c,t
assert c.index('bool cleaned=release()')<c.index('polaris_vm_decode(')
for t in ['store32','rebind_write','dp_write','vtotal_write','vram_read','vram_write']:assert t not in c,t
assert v['physical_read_plan']['maximum_load_attempts']==70 and not v['new_gpu_stores']
print('PINNED POLARIS VM AUDIT: PASS;three source hashes;25 compiled offsets match GMC8 including split16-VMID base banks;shared finite read-only controller;no table access/physical safety or ownership proof')
