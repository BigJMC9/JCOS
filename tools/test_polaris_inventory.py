#!/usr/bin/env python3
"""Exercise the production bounded inventory collector with injected CPU reads."""
import argparse, hashlib, json, os, subprocess, sys
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/inventory-host'))
p.add_argument('--snapshot',type=Path);p.add_argument('--rom',type=Path);a=p.parse_args()
if bool(a.snapshot)!=bool(a.rom):p.error('replay needs both --snapshot and --rom')
if a.snapshot and sys.byteorder!='little':p.error('binary replay requires a little-endian host')
r=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('inventory'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
 'tools/tests/polaris_inventory_test.c','kernel/tests/polaris_inventory_test.c',
 'kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/polaris_reservation.c',
 'kernel/polaris_surfaces.c','kernel/polaris_engine.c','kernel/polaris_vm.c',
 'kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c',
 'user/drivers/amd_polaris_rom.c','user/drivers/amd_polaris_rom_routes.c',
 'user/drivers/amd_polaris_rom_topology.c','user/drivers/amd_polaris_rom_memory.c','-o',str(exe)],cwd=r,check=True)
result=subprocess.run([str(exe),*([str(a.snapshot.resolve()),str(a.rom.resolve())] if a.snapshot else [])],cwd=r,check=True,capture_output=True,text=True)
print(result.stdout,end='')
if a.snapshot:
 lines=[v for v in result.stdout.splitlines() if v.startswith('INVENTORY_REPLAY_JSON=')];assert len(lines)==1
 v=json.loads(lines[0].split('=',1)[1]);v['input_sha256']={str(x.resolve()):hashlib.sha256(x.read_bytes()).hexdigest() for x in [a.snapshot,a.rom]}
 (out/'replay.json').write_text(json.dumps(v,indent=2)+'\n')
 raise SystemExit(0)

from test_polaris_inventory_export import run as test_export
test_export(exe,out)

capture=out/('inventory-capture'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-DJCOS_POLARIS_NATIVE_WRITE=1','-Ikernel','-Iinclude',
 'tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c',
 'kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/polaris_reservation.c',
 'kernel/polaris_surfaces.c','kernel/polaris_engine.c','kernel/polaris_vm.c',
 'kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c','-o',str(capture)],cwd=r,check=True)
for case in [*range(34),35,36,*range(2000,2684)]:
 q=subprocess.run([str(capture),'inventory',str(case)],cwd=r,capture_output=True,text=True)
 if q.returncode:raise RuntimeError('inventory capture case '+str(case)+' failed: '+q.stdout+q.stderr)
print('POLARIS JOINT CONTROLLER: PASS;720 fresh-process cases;all342 read/all-ones boundaries;readiness/preparation/ROM/cleanup;shared no retry;zero stores')
empty=out/('inventory-empty'+('.exe' if os.name=='nt' else ''))
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-DJCOS_POLARIS_NATIVE_WRITE=0','-Ikernel','-Iinclude',
 'tools/tests/polaris_inventory_empty_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c',
 'kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/polaris_reservation.c',
 'kernel/polaris_surfaces.c','kernel/polaris_engine.c','kernel/polaris_vm.c',
 'kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c','-o',str(empty)],cwd=r,check=True)
print(subprocess.check_output([str(empty)],text=True),end='')
