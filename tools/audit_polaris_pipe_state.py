#!/usr/bin/env python3
"""Compare compiled pipe-state routes with pinned DCE11.2 register definitions."""
import argparse, hashlib, json, os, re, subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-dir',type=Path,required=True)
p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/pipe-state-audit'));a=p.parse_args()
r=Path(__file__).resolve().parent.parent;v=json.loads((r/'docs/POLARIS_PIPE_STATE_REVIEW.json').read_text())
for item in v['sources']:
 assert hashlib.sha256((a.source_dir/item['file']).read_bytes()).hexdigest()==item['sha256'],item['file']
def definitions(name):
 return {m[0]:int(m[1],0) for m in re.findall(r'^#define\s+(\w+)\s+(0x[0-9a-fA-F]+|[0-9]+)\s*$',(a.source_dir/name).read_text(),re.M)}
d=definitions('dce_11_2_d.h');m=definitions('dce_11_2_sh_mask.h');expected=[]
for _ in range(2):
 for pipe in range(6):
  for field,name in enumerate(['PG_CONFIG','PG_ENABLE','PG_STATUS']):expected.append((pipe,field,4*d[f'mmPIPE{pipe}_{name}']))
 for pipe in range(6):
  for field,name in enumerate(['CRTC_CONTROL','GRPH_ENABLE','CUR_CONTROL','GRPH_UPDATE'],3):
   expected.append((pipe,field,4*d[f'mm{name}' if pipe==0 else f'mmDCP{pipe}_{name}'] if name not in ['CRTC_CONTROL'] else 4*d[f'mmCRTC{pipe}_CRTC_CONTROL']))
for pipe in range(6):
 assert m[f'PIPE{pipe}_PG_CONFIG__PIPE{pipe}_POWER_FORCEON_MASK']==1
 assert m[f'PIPE{pipe}_PG_ENABLE__PIPE{pipe}_POWER_GATE_MASK']==1
 for name,value in [('PGFSM_READ_DATA',0xFFFFFF),('DEBUG_PWR_STATUS',0x03000000),('DESIRED_PWR_STATE',0x10000000),('REQUESTED_PWR_STATE',0x20000000),('PGFSM_PWR_STATUS',0xC0000000)]:
  assert m[f'PIPE{pipe}_PG_STATUS__PIPE{pipe}_{name}_MASK']==value
for name,value in [('GRPH_MODE_UPDATE_PENDING',1),('GRPH_MODE_UPDATE_TAKEN',2),('GRPH_SURFACE_UPDATE_PENDING',4),('GRPH_SURFACE_UPDATE_TAKEN',8),('GRPH_UPDATE_LOCK',0x10000)]:assert m[f'GRPH_UPDATE__{name}_MASK']==value
assert m['CUR_CONTROL__CURSOR_EN_MASK']==1
out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
c=out/'schedule.c';c.write_text('#include <stdio.h>\n#include "polaris_pipe_state.h"\nint main(void){for(u32 n=0;n<84;++n){u32 p,o;PolarisPipeStateField f;if(!polaris_pipe_state_select(n,&p,&f)||!polaris_pipe_state_offset(p,f,0x40000,&o))return 1;printf("%u %u %u\\n",p,f,o);}return 0;}\n')
exe=out/('schedule'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',str(c),'kernel/polaris_pipe_state.c','kernel/lib.c','-o',str(exe)],cwd=r,check=True)
actual=[tuple(map(int,line.split())) for line in subprocess.check_output([str(exe)],text=True).splitlines()]
assert actual==expected and len(actual)==v['load_attempts']==84
assert set(x[2]&~4095 for x in actual)=={0,0x6000,0x7000,0x10000,0x11000}
assert v['new_register_stores']==[] and v['power_on_encoding_qualified'] is False and v['requirements_cleared']==[]
(out/'review-result.json').write_text(json.dumps(dict(result='PASS_COMPILED_84_RO_ROUTES_PINNED_DCE11_2',routes=actual,limits=v['limits']),indent=2)+'\n')
print('POLARIS PIPE STATE AUDIT: PASS;84 compiled routes;all18 power registers and masks;CRTC/GRPH/CURSOR/UPDATE;existing RO pages;power encoding unqualified;no stores or cleared requirements')
