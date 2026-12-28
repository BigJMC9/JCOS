#!/usr/bin/env python3
"""Exercise bounded pipe-state reads, cleanup and independent checked RAM export."""
import argparse, binascii, json, os, struct, subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cc',default='clang');p.add_argument('--build-dir',type=Path,default=Path('build/pipe-state-host'))
a=p.parse_args();r=Path(__file__).resolve().parent.parent;out=a.build_dir.resolve();out.mkdir(parents=True,exist_ok=True)
def build(name,sources,enabled=False):
 exe=out/(name+('.exe' if os.name=='nt' else ''))
 subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-Ikernel','-Iinclude',
  *(['-DJCOS_POLARIS_NATIVE_WRITE=1'] if enabled else []),*sources,'-o',str(exe)],cwd=r,check=True)
 return exe
exe=build('pipe-state',['tools/tests/polaris_pipe_state_test.c','kernel/tests/polaris_pipe_state_test.c',
 'kernel/polaris_pipe_state.c','kernel/lib.c'])
print(subprocess.check_output([str(exe)],text=True),end='')
fixture=out/'replay-fixture.bin';fixture.write_bytes(struct.pack('<84I',*range(84)))
replayed=json.loads(subprocess.check_output([str(exe),'--snapshot',str(fixture)],text=True))
assert replayed['crc32']==binascii.crc32(fixture.read_bytes())
assert replayed['samples'][0]['pipes'][5]==[15,16,17,38,39,40,41]
for raw in [b'',fixture.read_bytes()[:-1],fixture.read_bytes()+b'\0',b'\xff'*336]:
 damaged=out/'replay-damaged.bin';damaged.write_bytes(raw)
 assert subprocess.run([str(exe),'--snapshot',str(damaged)],capture_output=True).returncode
from test_polaris_pipe_state_export import run
run(exe,out)
capture=build('pipe-capture',['tools/tests/polaris_memory_capture_test.c','kernel/polaris_link_capture.c',
 'kernel/polaris_pipe_state.c','kernel/polaris_surface_record.c','kernel/polaris_inventory.c',
 'kernel/polaris_memory_plan.c','kernel/polaris_reservation.c','kernel/polaris_surfaces.c',
 'kernel/polaris_engine.c','kernel/polaris_vm.c','kernel/polaris_memory_map.c','kernel/polaris_profile.c','kernel/lib.c'],True)
cases=[*range(38),*range(4000,4168)]
for case in cases:
 q=subprocess.run([str(capture),'pipe-state',str(case)],cwd=r,capture_output=True,text=True)
 if q.returncode:raise RuntimeError(f'pipe-state controller case {case}: {q.stdout}{q.stderr}')
print(f'POLARIS PIPE CONTROLLER: PASS;{len(cases)} fresh processes;all84 failed/all-ones reads;preparation/hold/cleanup;shared no retry;zero stores')
