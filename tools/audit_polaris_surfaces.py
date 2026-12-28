#!/usr/bin/env python3
"""Compare compiled six-pipe selectors with pinned AMD DCE11.2 definitions."""
import argparse,hashlib,json,re,subprocess,os
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--source-dir',type=Path,required=True);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/surfaces-audit'))
a=p.parse_args();r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
review=json.loads((r/'docs/POLARIS_SURFACES_REVIEW.json').read_text())
for source in review['sources']:
    assert hashlib.sha256((a.source_dir/source['file']).read_bytes()).hexdigest()==source['sha256'],source['file']
def define(file,name):
    m=re.search(r'^\s*#define\s+'+re.escape(name)+r'\s+(0x[\da-fA-F]+|\d+)\b',(a.source_dir/file).read_text(),re.M)
    assert m,name
    return int(m[1],0)
source=o/'selectors.c'
source.write_text('#include <stdio.h>\n#include "polaris_surfaces.h"\nint main(void){for(u32 p=0;p<6;++p)for(u32 f=0;f<POLARIS_SURFACE_FIELDS;++f){u32 o;if(!polaris_surfaces_offset(p,f,0x40000,&o))return 1;printf("%u %u %u\\n",p,f,o);}return 0;}\n')
exe=o/('selectors.exe' if os.name=='nt' else 'selectors')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections',
    '-Ikernel','-Iinclude',str(source),'kernel/polaris_surfaces.c','kernel/polaris_reservation.c',
    'kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c',
    '-Wl,--gc-sections','-o',str(exe)],cwd=r,check=True)
fields=['CRTC_CONTROL','CRTC_BLANK_CONTROL','CRTC_INTERLACE_CONTROL','GRPH_ENABLE','GRPH_CONTROL','GRPH_SWAP_CNTL',
    'GRPH_PRIMARY_SURFACE_ADDRESS','GRPH_PRIMARY_SURFACE_ADDRESS_HIGH','GRPH_PITCH','GRPH_SURFACE_OFFSET_X',
    'GRPH_SURFACE_OFFSET_Y','GRPH_X_START','GRPH_Y_START','GRPH_X_END','GRPH_Y_END',
    'GRPH_SECONDARY_SURFACE_ADDRESS','GRPH_SECONDARY_SURFACE_ADDRESS_HIGH','CUR_CONTROL','CUR_SURFACE_ADDRESS',
    'CUR_SURFACE_ADDRESS_HIGH','CUR_SIZE']
rows=subprocess.check_output([str(exe)],text=True).splitlines();assert len(rows)==126
for line in rows:
    pipe,field,offset=map(int,line.split());name=fields[field]
    prefix=('CRTC' if field<3 else 'DCP')+str(pipe)+'_'
    assert define('dce_11_2_d.h','mm'+prefix+name)*4==offset,(pipe,field,offset)
for name,value in {'CUR_CONTROL__CURSOR_EN_MASK':1,'CUR_CONTROL__CURSOR_MODE_MASK':0x300,
    'CUR_SIZE__CURSOR_HEIGHT_MASK':0x7F,'CUR_SIZE__CURSOR_WIDTH_MASK':0x7F0000,
    'CUR_SURFACE_ADDRESS_HIGH__CURSOR_SURFACE_ADDRESS_HIGH_MASK':255,
    'GRPH_SECONDARY_SURFACE_ADDRESS__GRPH_SECONDARY_SURFACE_ADDRESS_MASK':0xFFFFFF00,
    'GRPH_SECONDARY_SURFACE_ADDRESS_HIGH__GRPH_SECONDARY_SURFACE_ADDRESS_HIGH_MASK':255}.items():
    assert define('dce_11_2_sh_mask.h',name)==value,name
upstream=(a.source_dir/'dce_v11_0.c').read_text()
for token in ['RREG32(mmCUR_CONTROL','CURSOR_MODE, 2','cursor_width - 1','cursor_height - 1',
    'max_cursor_width = 128','max_cursor_height = 128','mmCUR_SURFACE_ADDRESS_HIGH','mmGRPH_SECONDARY_SURFACE_ADDRESS']:
    assert token in upstream,token
assert review['load_attempts']==272 and review['fields_per_pipe']==21
assert review['range_policy']['allocator_provider'] is False
print('PINNED POLARIS SURFACES AUDIT: PASS;4 source hashes;126 compiled selectors;cursor/secondary masks;128x128 bound;no physical allocation authority')
