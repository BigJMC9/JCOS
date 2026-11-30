"""Test retained scanout binding with the production PCI assignment lifecycle."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang')
p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'))
a=p.parse_args();root=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
exe=out/('scanout-binding.exe' if os.name=='nt' else 'scanout-binding')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
    'tools/tests/scanout_binding_test.c','kernel/scanout_binding.c','kernel/scanout_memory.c',
    'kernel/pci_assignment.c','kernel/device_resource.c','kernel/lib.c','-o',str(exe)],cwd=root,check=True)
subprocess.run([str(exe)],cwd=root,check=True)
