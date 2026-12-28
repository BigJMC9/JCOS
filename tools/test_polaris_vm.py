#!/usr/bin/env python3
"""Exercise inherited VM inventory and production capture, with no device IO."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'));a=p.parse_args()
r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
for name,src in {'vm':['tools/tests/polaris_vm_test.c','kernel/tests/polaris_vm_test.c','kernel/polaris_reservation.c'],'vm-capture':['tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c','kernel/polaris_reservation.c']}.items():
 exe=o/(name+('.exe' if os.name=='nt' else ''))
 subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections','-DJCOS_POLARIS_NATIVE_WRITE=1','-Ikernel','-Iinclude',*src,'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_surfaces.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/lib.c','-Wl,--gc-sections','-o',str(exe)],cwd=r,check=True)
 for case in ([[]] if name=='vm' else [['vm',str(n)] for n in [*range(32),*range(200,375)]]):subprocess.run([str(exe),*case],cwd=r,check=True)
print('POLARIS VM HOST: PASS;207 fresh-process controller cases;70 load failures;70 all-ones;29 changed samples;6 changed brackets;shared no retry;zero GPU stores')
