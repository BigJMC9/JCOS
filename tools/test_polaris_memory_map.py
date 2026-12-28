#!/usr/bin/env python3
"""Test memory translation validation and the bounded read-only controller."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'))
a=p.parse_args();root=Path(__file__).resolve().parent.parent
out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
for name,sources in {
 'memory-map':['tools/tests/polaris_memory_map_test.c','kernel/tests/polaris_memory_map_test.c','kernel/polaris_reservation.c'],
 'memory-capture':['tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c','kernel/polaris_reservation.c'],
}.items():
 exe=out/(name+('.exe' if os.name=='nt' else ''))
 subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror',
  '-ffunction-sections','-fdata-sections','-DJCOS_POLARIS_NATIVE_WRITE=1',
  '-Ikernel','-Iinclude',*sources,'kernel/polaris_surfaces.c','kernel/polaris_memory_map.c','kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_profile.c','kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/lib.c',
  '-Wl,--gc-sections','-o',str(exe)],cwd=root,check=True)
 for case in ([0] if name=='memory-map' else [*range(31),*range(40,60)]):
  subprocess.run([str(exe),str(case)],cwd=root,check=True)
 if name=='memory-capture':
  for case in [*range(34),*range(100,166)]:
   subprocess.run([str(exe),'reservation',str(case)],cwd=root,check=True)
  print('RESERVATION CONTROLLER: PASS;100 fresh-process cases;24 load failures;24 all-ones;18 changed samples/brackets;ROM after cleanup;shared no retry;zero stores')
print('POLARIS MEMORY MAP/CONTROLLER HOST TESTS: PASS')
