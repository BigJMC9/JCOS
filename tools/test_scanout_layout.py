#!/usr/bin/env python3
"""Checked layout/renderer and production Ring3 layout admission using host RAM."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'))
a=p.parse_args();r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
base=[a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude']
shared=['user/drivers/scanout_render.c','kernel/font8x8.c']
sets=[('scanout-layout',['tools/tests/scanout_layout_test.c']+shared,[])]
for role in [1,2]:sets.append(('polaris-layout-role'+str(role),['tools/tests/polaris_layout_protocol_test.c','user/polaris_native.c']+shared+['user/drivers/amd_polaris_plane.c','user/drivers/amd_polaris_program.c','user/drivers/amd_polaris_vtotal.c','user/drivers/amd_polaris_dp.c'],['-DPOLARIS_NATIVE_ROLE='+str(role)]))
for name,sources,flags in sets:
 exe=o/(name+('.exe' if os.name=='nt' else ''));subprocess.run(base+flags+sources+['-o',str(exe)],cwd=r,check=True);subprocess.run([str(exe)],cwd=r,check=True)
