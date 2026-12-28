#!/usr/bin/env python3
"""Check display memory-user inventory with CPU doubles; never touch hardware."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'))
a=p.parse_args();r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
for name,sources in {
    'surfaces':['tools/tests/polaris_surfaces_test.c','kernel/tests/polaris_surfaces_test.c'],
    'surfaces-capture':['tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c','kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c']
}.items():
    exe=o/(name+('.exe' if os.name=='nt' else ''))
    subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections',
        '-DJCOS_POLARIS_NATIVE_WRITE=1','-Ikernel','-Iinclude',*sources,'kernel/polaris_surfaces.c',
        'kernel/polaris_reservation.c','kernel/polaris_vm.c','kernel/polaris_engine.c','kernel/polaris_profile.c','kernel/polaris_memory_map.c','kernel/polaris_inventory.c','kernel/polaris_memory_plan.c','kernel/lib.c',
        '-Wl,--gc-sections','-o',str(exe)],cwd=r,check=True)
    cases=[[]] if name=='surfaces' else [['surfaces',str(n)] for n in [*range(31),*range(1000,1692)]]
    for case in cases:
        q=subprocess.run([str(exe),*case],cwd=r,capture_output=True,text=True)
        if q.returncode:print(q.stdout+q.stderr);raise SystemExit(q.returncode)
print('POLARIS SURFACES HOST: PASS;723 fresh-process controller cases;all272 load/ones boundaries;all130 changed samples;12 brackets;zero stores;shared no retry')
