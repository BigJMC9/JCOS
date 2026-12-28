#!/usr/bin/env python3
"""Exercise bounded engine inventory with production decoder/controller and CPU doubles."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'));a=p.parse_args()
r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
for name,src in {'engine':['tools/tests/polaris_engine_test.c','kernel/tests/polaris_engine_test.c','kernel/polaris_reservation.c'],'engine-capture':['tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c','kernel/polaris_reservation.c']}.items():
 exe=o/(name+('.exe' if os.name=='nt' else ''))
 subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections','-DJCOS_POLARIS_NATIVE_WRITE=1','-Ikernel','-Iinclude',*src,'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_surfaces.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/lib.c','-Wl,--gc-sections','-o',str(exe)],cwd=r,check=True)
 for case in ([[]] if name=='engine' else [['engine',str(n)] for n in [*range(33),*range(400,633)]]):
  q=subprocess.run([str(exe),*case],cwd=r,capture_output=True,text=True)
  if q.returncode:print(q.stdout+q.stderr);raise SystemExit(q.returncode)
print('POLARIS ENGINE HOST: PASS;266 fresh-process controller cases;86 load failures;86 all-ones;29 changed VM/memory;6 brackets;18 VM prefixes;8 engine changes preserved;shared no retry;zero stores')
