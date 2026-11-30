#!/usr/bin/env python3
"""Exercise the kernel offset allocator and lifetime rules without GPU access."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'))
a=p.parse_args();root=Path(__file__).resolve().parent.parent
out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('scanout-memory.exe' if os.name=='nt' else 'scanout-memory')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
 'tools/tests/scanout_memory_test.c','kernel/tests/scanout_memory_test.c',
 'kernel/scanout_memory.c','kernel/lib.c','-o',str(exe)],cwd=root,check=True)
subprocess.run([str(exe)],cwd=root,check=True)
