#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/polaris_driver.h"
#include "../../kernel/tests/polaris_dp_ram.h"
#include "../../user/drivers/amd_polaris_dp.h"
#include "../../kernel/ipc.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"DP transport bad%u prefix%u line%d %s\n",bad,prefix,__LINE__,#x);exit(1);}}while(0)
static u32 bad,prefix,tail,at,sends,receives,replies,trace_count;static u64 clock_;
static PolarisDriver d;static Process kernel;static PolarisDpRam ram;
static struct {u32 op,field,value;} trace[177];
static bool admitted(void *c){(void)c;return bad!=7;}
static bool read_io(void *c,u32 f,u32 *v){bool ok=polaris_dp_ram_read(c,f,v);return ok&&bad!=8;}
static bool write_io(void *c,u32 f,u32 v){bool ok=polaris_dp_ram_write(c,f,v);return ok&&bad!=9;}
static bool wait_io(void *c,bool p){return polaris_dp_ram_wait(c,p)&&bad!=10;}
static int record(void *c,JcosU32 op,JcosU32 f,JcosU32 v,JcosU32 *out){
 (void)c;CHECK(trace_count<177);trace[trace_count].op=op;trace[trace_count].field=f;trace[trace_count++].value=v;*out=0;
 if(op==1)return polaris_dp_ram_read(&ram,f,out);if(op==2)return polaris_dp_ram_write(&ram,f,v);return polaris_dp_ram_wait(&ram,f!=0);
}
Process *process_kernel(void){return &kernel;}
bool timer_initialized(void){return bad!=23;}
u32 timer_frequency(void){return bad==14&&receives?101:bad==24?1001:100;}
u64 timer_ticks(void){if(bad==13&&receives)clock_+=201;return clock_;}
bool device_mmio_interrupts_enabled(void){return bad!=25;}
bool scheduler_preemption_enabled(void){return bad!=26;}
void interrupts_disable(void){}
void interrupts_enable(void){}
bool scheduler_yield(void){return false;}
bool managed_service_connection_current(ManagedService *s,const ManagedServiceConnection *c){return s==&d.service&&c==&d.connection&&!(bad==27&&receives);}
u64 managed_service_process_id(ManagedService *s){(void)s;return bad==15&&receives?201:d.process_id;}
bool managed_service_idle(ManagedService *s){(void)s;return bad!=22;}
bool managed_service_send_oneway(ManagedService *s,const ManagedServiceConnection *c,const IpcMessage *q){
 CHECK(s==&d.service&&c==&d.connection&&q->word_count==4&&q->words[0]==POLARIS_NATIVE_HEADER(POLARIS_NATIVE_DP)&&q->words[1]==d.role&&q->words[2]==prefix&&!q->words[3]);++sends;return bad!=28;
}
bool ipc_receive_blocking_for(Process *p,CapabilityHandle cap,IpcMessage *q,u64 timeout){
 CHECK(p==&kernel&&cap==61&&timeout&&timeout<=200);++receives;memset(q,0,sizeof(*q));q->word_count=4;q->words[1]=51;
 bool past=prefix&&ram.writes>=prefix;
 if(past&&tail==0)return false;
 if(at==trace_count||bad==19||(past&&tail==2)){
  q->words[0]=POLARIS_NATIVE_REPLY;q->words[2]=POLARIS_NATIVE_DP;q->words[3]=3;
  if(bad==20)++q->words[3];if(bad==21)++q->words[2];return true;
 }
 CHECK(at<trace_count);q->words[0]=POLARIS_DP_REQUEST;q->words[2]=POLARIS_DP_TAG(at+1,trace[at].op,trace[at].field);q->words[3]=trace[at].value;++at;
 if(bad==1)q->word_count=3;if(bad==2)q->words[0]^=1;if(bad==3)q->words[1]^=1;
 if(bad==4)q->words[2]^=1ULL<<32;if(bad==5)q->words[3]^=1;if(bad==6)q->words[2]^=1;
 return bad!=11;
}
bool ipc_send_blocking_for(Process *p,CapabilityHandle cap,const IpcMessage *q,u64 timeout){
 CHECK(p==&kernel&&cap==62&&timeout&&timeout<=200&&q->word_count==4&&q->words[0]==POLARIS_DP_RESPONSE&&q->words[1]==51);
 CHECK(q->words[2]==POLARIS_DP_TAG(at,trace[at-1].op,trace[at-1].field));++replies;return bad!=12;
}
static void reset(u32 role){
 memset(&d,0,sizeof(d));d.layout_ready=true;d.process_id=200;d.role=role;d.program_attempted=role==1;
 CHECK(polaris_surface_runtime_init(polaris_profile_qualified(),0x200000,0x300000,&d.runtime));
 d.connection.incarnation=51;d.connection.receive_handle=61;d.connection.send_handle=62;
 at=sends=receives=replies=0;clock_=0;polaris_dp_ram_init(&ram);ram.keepout=true;
}
int main(void){
 polaris_dp_ram_init(&ram);ram.keepout=true;PolarisUserDpIo user={0,record};u32 delta;CHECK(polaris_user_dp(&user,0,&delta));
 for(bad=0;bad<=30;++bad){
  reset(1);if(bad==16)d.dp_attempted=true;if(bad==17)d.retained_only=true;if(bad==18)d.program_attempted=false;if(bad==29)d.runtime.profile=(void*)1;
  if(bad==30)d.layout_ready=false;
  PolarisDpIo io={&ram,admitted,read_io,write_io,wait_io};PolarisDpResult result;
  bool ok=polaris_driver_dp(&d,&io,0,&result);CHECK(ok==(bad==0)&&ram.writes<=5&&!ram.violation);
  if(bad==30)CHECK(!sends&&!receives&&!ram.reads&&!ram.writes);
  if(!bad)CHECK(result.complete&&result.write_attempts==5&&result.frame_delta==3&&receives==trace_count+1&&replies==trace_count);
  if(bad>=1&&bad<=7)CHECK(!ram.reads&&!ram.writes);
  if(bad==9)CHECK(ram.writes==1&&!result.complete);
  if(bad==20||bad==21||bad==22)CHECK(result.complete&&!ok);
  u32 sent=sends,recv=receives;if(d.dp_attempted)CHECK(!polaris_driver_dp(&d,&io,0,&result)&&sent==sends&&recv==receives);
 }
 bad=0;
 for(prefix=1;prefix<=5;++prefix)for(tail=0;tail<3;++tail){
  reset(2);PolarisDpIo io={&ram,admitted,read_io,write_io,wait_io};PolarisDpResult result;
  CHECK(!polaris_driver_dp(&d,&io,prefix,&result)&&ram.writes==prefix&&!result.complete&&result.write_attempts==prefix&&!ram.violation);
  u32 reads=ram.reads,writes=ram.writes;CHECK(!polaris_driver_dp(&d,&io,0,&result)&&reads==ram.reads&&writes==ram.writes);
 }
 puts("POLARIS DP TRANSPORT: PASS;production broker31 success/envelope/IO/deadline/identity/layout-readiness/profile/clock/CPU cases;all5prefixes x fault/continued-IO/forged-completion;noIOpastprefix,no replay;RAM only.");return 0;
}
