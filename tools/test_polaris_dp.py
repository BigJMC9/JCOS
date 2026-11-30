#!/usr/bin/env python3
"""Exercise independent DP sequencer/gate against a test-only register model."""
import argparse,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/host-tests'));a=p.parse_args()
r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True);e=o/('polaris-dp.exe' if os.name=='nt' else 'polaris-dp')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',*['tools/tests/polaris_dp_test.c','kernel/polaris_dp_gate.c','kernel/polaris_profile.c','user/drivers/amd_polaris_dp.c','kernel/lib.c'],'-o',str(e)],cwd=r,check=True)
subprocess.run([str(e)],check=True)

e=o/('polaris-dp-transport.exe' if os.name=='nt' else 'polaris-dp-transport')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',*['tools/tests/polaris_dp_transport_test.c','kernel/polaris_dp_broker.c','kernel/polaris_dp_gate.c','kernel/polaris_profile.c','user/drivers/amd_polaris_dp.c','kernel/lib.c'],'-o',str(e)],cwd=r,check=True)
subprocess.run([str(e)],check=True)
