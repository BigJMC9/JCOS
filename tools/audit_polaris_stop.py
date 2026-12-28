#!/usr/bin/env python3
"""Check pinned stop facts and keep the preparation module outside live drivers."""
import argparse, hashlib, json, re
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parent.parent;v=json.loads((r/'docs/POLARIS_STOP_REVIEW.json').read_text())
for item in v['sources']:
 raw=(a.source_dir/item['file']).read_bytes();assert hashlib.sha256(raw).hexdigest()==item['sha256']
source=(a.source_dir/'dce_v11_0.c').read_text()
def body(name):
 m=re.search(r'static void '+name+r'\([^)]*\)\s*\{',source);assert m,name
 start=m.end();depth=1
 for n in range(start,len(source)):
  depth+=(source[n]=='{')-(source[n]=='}')
  if not depth:return source[start:n]
 raise AssertionError(name)
enable=body('dce_v11_0_grph_enable');assert 'WREG32(mmGRPH_ENABLE + amdgpu_crtc->crtc_offset, 0);' in enable
disable=body('dce_v11_0_crtc_disable')
assert disable.index('dce_v11_0_crtc_dpms')<disable.index('dce_v11_0_grph_enable(crtc, false)')<disable.index('atombios_crtc_powergate')
prepare=body('dce_v11_0_crtc_prepare');assert 'atombios_crtc_powergate' in prepare and 'ATOM_DISABLE' in prepare
make=(r/'Makefile.msys2').read_text();assert 'user_amd_polaris_stop' not in make
for folder in ['kernel','user']:
 for path in (r/folder).rglob('*.c'):
  if path.name=='amd_polaris_stop.c':continue
  assert 'polaris_stop_model_run(' not in path.read_text(),str(path)
assert v['physical_provider'] is False and v['register_stores_authorized']==[]
assert v['model_only']=={'target_mask':60,'zero_stores':4,'maximum_reads':372,'maximum_admission_calls':377}
print('POLARIS STOP AUDIT: PASS; pinned GRPH_ENABLE zero/DPMS/power ordering; unlinked CPU model; no physical provider or new store authority')
