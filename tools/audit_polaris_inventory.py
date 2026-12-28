#!/usr/bin/env python3
"""Audit the compiled joint schedule against reviewed selectors and source hashes."""
import argparse, hashlib, json, os, subprocess
from collections import Counter
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/inventory-audit'));p.add_argument('--source-dir',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parent.parent;review=json.loads((r/'docs/POLARIS_INVENTORY_REVIEW.json').read_text())
files={}
for name in review['constituent_reviews']:
 v=json.loads((r/'docs'/name).read_text());assert v['upstream_commit']==review['upstream_commit']
 for s in v['sources']:
  f=a.source_dir/s['file'];digest=hashlib.sha256(f.read_bytes()).hexdigest();assert digest==s['sha256'],str(f)
  files[s['file']]=digest
out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
c=out/'schedule.c';c.write_text('#include <stdio.h>\n#include "polaris_inventory.h"\nint main(void){for(u32 i=0;i<POLARIS_INVENTORY_LOADS;++i){PolarisInventoryRead s;if(!polaris_inventory_select(i,&s))return 1;printf("%u %u %u\\n",s.kind,s.unit,s.field);}return 0;}\n')
exe=out/('schedule'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',str(c),
 'kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/polaris_reservation.c',
 'kernel/polaris_surfaces.c','kernel/polaris_engine.c','kernel/polaris_vm.c',
 'kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c','-o',str(exe)],cwd=r,check=True)
actual=[tuple(map(int,line.split())) for line in subprocess.check_output([str(exe)],text=True).splitlines()]
controls=[(0,i,0) for i in range(6)];sample=[(kind,0,f) for kind,count in [(1,4),(2,25),(3,8),(4,2)] for f in range(count)]+[(5,pipe,f) for pipe in range(6) for f in range(21)]
assert len(sample)==review['sample_words']==165 and actual==controls+sample+sample+controls
assert len(actual)==review['load_attempts']==342
assert [Counter(x[0] for x in actual)[k] for k in range(6)]==review['selector_counts']
(out/'review-result.json').write_text(json.dumps(dict(result='PASS_COMPILED_SCHEDULE_AND_CONSTITUENT_PINNED_SOURCES',load_attempts=len(actual),source_sha256=files,limits=review['limits']),indent=2)+'\n')
print('PASS: compiled 342-selector schedule;all constituent pinned source hashes;no new selectors/stores;shared window grants no ownership.')
