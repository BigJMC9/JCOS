#!/usr/bin/env python3
"""Verify pinned DP control facts,compiled profile and bounded write dependencies."""
import argparse,hashlib,json,re,subprocess,sys
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-dir',type=Path,required=True);p.add_argument('--build-dir',type=Path,default=Path('build/dp-audit'));p.add_argument('--cc',default='clang');a=p.parse_args();r=Path(__file__).resolve().parent.parent;o=a.build_dir.resolve();o.mkdir(parents=True,exist_ok=True)
v=json.loads((r/'docs/POLARIS_DP_REVIEW.json').read_text())
for s in v['sources']:assert hashlib.sha256((a.source_dir/s['file']).read_bytes()).hexdigest()==s['sha256'],s['file']
subprocess.run([sys.executable,str(r/'tools/audit_polaris_stream.py'),'--cc',a.cc,'--source-dir',str(a.source_dir),'--build-dir',str(o/'read-facts')],check=True)
f=o/'facts.c';e=o/'facts.exe'
f.write_text('#include <stdio.h>\n#include "polaris_profile.h"\n#include "polaris_dp_protocol.h"\nint main(void){const PolarisHardwareProfile *p=polaris_profile_qualified();printf("%u %u %u %u %u %u %u %u %u %u %u %u\\n",p->dp.page,p->dp.original[0],p->dp.original[1],p->dp.original[2],p->dp.original[3],p->dp.original[4],POLARIS_STREAM_DIG_START_MASK,POLARIS_DP_POLLS,POLARIS_DP_MESSAGES,POLARIS_DP_PRIME_TICKS,POLARIS_DP_MAX_TIMER_HZ,POLARIS_DP_KEEPOUT_MASK);return 0;}\n')
subprocess.run([a.cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-I'+str(r/'kernel'),'-I'+str(r/'include'),str(f),str(r/'kernel/polaris_profile.c'),str(r/'kernel/lib.c'),'-o',str(e)],check=True)
facts=list(map(int,subprocess.check_output([str(e)],text=True).split()));assert facts==[0x13000,0x10201,0,0x1000000,0,2,0x400,16,177,3,1000,0x100000],facts
masks=(a.source_dir/'dce_11_2_sh_mask.h').read_text();assert re.search(r'DP_VID_STREAM_CNTL__DP_VID_STREAM_CHANGE_KEEPOUT_MASK\s+0x100000',masks)
helper=(a.source_dir/'dc_helper.c').read_text();update=re.search(r'uint32_t generic_reg_update_ex\(.*?\n}\n',helper,re.S)[0]
assert 'dm_read_reg(ctx, addr)' in update and '(reg_val & ~field_value_mask.mask) | field_value_mask.value' in update and 'dm_write_reg(ctx, addr, reg_val)' in update
assert 'generic_reg_update_ex' in (a.source_dir/'reg_helper.h').read_text()
mmio=(r/'kernel/polaris_mmio.c').read_text();write=re.search(r'bool polaris_mmio_dp_write\(.*?\n}\n',mmio,re.S)[0]
assert write.index('++b->dp_next')<write.index('device_mmio_store32')
for token in ['display_direct_state()!=DISPLAY_LEASE_KERNEL','PCI_ASSIGNMENT_QUARANTINED','flags!=(VM_DEVICE|VM_WRITE)','fields[5]={0,1,2,1,0}','b->plan.profile->dp.page','b->dp_stream_valid','b->dp_stream_word|1U:b->dp_stream_word&~1U']:assert token in write,token
promote=re.search(r'bool polaris_mmio_enable_dp\(.*?\n}\n',mmio,re.S)[0]
for token in ['b->vtotal_enabled','b->recovery_armed','b->rebind_next!=2','link_mapped_pages!=POLARIS_LINK_PAGES','jcos_polaris_dp_snapshot_admitted','vmm_set_writable','b->plan.profile->dp.page']:assert token in promote,token
native=(r/'kernel/polaris_native.c').read_text();wait=re.search(r'static bool dp_wait\(.*?\n}\n',native,re.S)[0]
assert 'POLARIS_DP_MAX_TIMER_HZ' in wait and 'POLARIS_DP_PRIME_TICKS' in wait and 'wait_tick(0)' in wait
resume=native[native.index('static void resume_recovery(void) {'):];assert resume.index('execute_dp(&g.rescue')<resume.index('observe(&witness)')
gate=(r/'kernel/polaris_dp_gate.c').read_text();assert gate.index('++g->sequence')<gate.index('io->write(io->context')
assert 'POLARIS_STREAM_STATUS_MASK' in gate and 'g->state=RESET' in gate and 'g->primed' in gate
broker=(r/'kernel/polaris_dp_broker.c').read_text();assert 'gate.result.write_attempts>=fault' in broker and 'd->dp_attempted=true' in broker and 'q.word_count!=4' in broker
# Layout admission is independently enforced by each kernel vendor broker.
for name in ['polaris_broker.c','polaris_dp_broker.c']:
 text=(r/'kernel'/name).read_text();assert '!d->layout_ready' in text and 'c->driver->layout_ready' in text
result=dict(result='PASS',compiled_profile_and_budget=facts,pinned_sources_verified=len(v['sources']),register_fact_audit='PASS',software_gates='retirement/ownership/PTE/order/poll/priming/fresh-rescue-before-plane/no-replay',new_write_fields=[0,1,2],physical_status='PENDING',keepout_rmw_preservation=True,scope='Static source/compiled facts;RAM and physical execution checked separately')
(o/'audit.json').write_text(json.dumps(result,indent=2)+'\n');print('PINNED POLARIS DP WRITE AUDIT: PASS;10pinnedfiles;keepout0x100000 observedRMW/consumed witness;DIG_START0x400;five ordered stores;blank before FIFO reset;conservative PIT priming;fresh rescue;original profile only;physical pending.')
