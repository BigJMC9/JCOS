#!/usr/bin/env python3
"""Exercise production reservation planning; synthetic offsets, no GPU access."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'));a=p.parse_args()
r=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('polaris-reservation.exe' if os.name=='nt' else 'polaris-reservation')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
 'tools/tests/polaris_reservation_test.c','kernel/tests/polaris_reservation_test.c',
 'kernel/polaris_reservation.c','kernel/polaris_surfaces.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c',
 'kernel/scanout_memory.c','kernel/lib.c','-o',str(exe)],cwd=r,check=True)
subprocess.run([str(exe)],check=True)
