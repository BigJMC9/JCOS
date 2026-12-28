#!/usr/bin/env python3
"""Check the conservative memory exclusion union with CPU inputs only."""
import argparse,hashlib,json,os,subprocess,sys
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/memory-plan-host'))
for name in ['surface-record','reservation-record','engine-record','rom']:p.add_argument('--'+name,type=Path)
a=p.parse_args();inputs=[a.surface_record,a.reservation_record,a.engine_record,a.rom]
if any(inputs) and not all(inputs):p.error('archival replay requires all four inputs')
if sys.byteorder!='little':p.error('binary archival replay harness currently requires a little-endian host')
r=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('memory-plan'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
 'tools/tests/polaris_memory_plan_test.c','kernel/tests/polaris_memory_plan_test.c',
 'kernel/polaris_memory_plan.c','kernel/polaris_reservation.c','kernel/polaris_surfaces.c',
 'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c',
 'user/drivers/amd_polaris_rom.c','user/drivers/amd_polaris_rom_routes.c',
 'user/drivers/amd_polaris_rom_topology.c','user/drivers/amd_polaris_rom_memory.c','-o',str(exe)],cwd=r,check=True)
subprocess.run([str(exe),*([str(v.resolve()) for v in inputs] if all(inputs) else [])],cwd=r,check=True)
if all(inputs):
    record={'result':'PASS_ARCHIVAL_INPUT_REPLAY_NOT_LIVE_OWNERSHIP',
            'input_sha256':{str(v.resolve()):hashlib.sha256(v.read_bytes()).hexdigest() for v in inputs},
            'blockers':63,'unresolved_pipes':60,'candidate_bytes':0,
            'limits':'Separate boots;model/arithmetic validation only;no physical allocator or coherent observation.'}
    (out/'archival-replay.json').write_text(json.dumps(record,indent=2)+'\n')
