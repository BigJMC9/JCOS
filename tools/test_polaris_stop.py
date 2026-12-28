#!/usr/bin/env python3
"""Check the kernel stop proposal and unlinked Ring3 sequencing model in RAM."""
import argparse, hashlib, json, os, subprocess, sys
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/stop-host'))
p.add_argument('--snapshot',type=Path);p.add_argument('--rom',type=Path);a=p.parse_args()
if bool(a.snapshot)!=bool(a.rom):p.error('replay needs both --snapshot and --rom')
if a.snapshot and sys.byteorder!='little':p.error('binary replay requires little-endian host')
r=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('stop.exe' if os.name=='nt' else 'stop')
sources=['tools/tests/polaris_stop_test.c','kernel/tests/polaris_stop_plan_test.c',
 'kernel/polaris_stop_plan.c','user/drivers/amd_polaris_stop.c','kernel/polaris_inventory.c',
 'kernel/polaris_memory_plan.c','kernel/polaris_reservation.c','kernel/polaris_surfaces.c',
 'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c',
 'kernel/lib.c','user/drivers/amd_polaris_rom.c','user/drivers/amd_polaris_rom_routes.c',
 'user/drivers/amd_polaris_rom_topology.c','user/drivers/amd_polaris_rom_memory.c']
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',*sources,'-o',str(exe)],cwd=r,check=True)
q=subprocess.run([str(exe),*([str(a.snapshot.resolve()),str(a.rom.resolve())] if a.snapshot else [])],capture_output=True,text=True,cwd=r)
print(q.stdout,end='');print(q.stderr,end='',file=sys.stderr);q.check_returncode()
obj=out/'stop-freestanding.o'
subprocess.run([a.cc,'--target=x86_64-unknown-none-elf','-std=c11','-O2',
 '-ffreestanding','-fno-builtin','-mgeneral-regs-only','-mno-red-zone',
 '-Wall','-Wextra','-Werror','-c','user/drivers/amd_polaris_stop.c','-o',str(obj)],cwd=r,check=True)
undefined=subprocess.check_output(['llvm-nm','--undefined-only',str(obj)],text=True)
assert not undefined.strip(),undefined
print('POLARIS STOP FREESTANDING: PASS; no undefined runtime helpers')
if a.snapshot:
 lines=[v for v in q.stdout.splitlines() if v.startswith('STOP_REPLAY_JSON=')];assert len(lines)==1
 v=json.loads(lines[0].split('=',1)[1]);v['input_sha256']={str(x.resolve()):hashlib.sha256(x.read_bytes()).hexdigest() for x in [a.snapshot,a.rom]}
 (out/'replay.json').write_text(json.dumps(v,indent=2)+'\n')
