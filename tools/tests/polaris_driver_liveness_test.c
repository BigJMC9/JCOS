/* Actual Polaris RPC/progress helpers; service/IPC/console doubles only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/polaris_driver.h"
#include "../../kernel/system_console.h"
#include "../../kernel/ipc.h"
#include "../../kernel/timer.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"driver liveness case%d line%d %s\n",bad,__LINE__,#x);exit(1);}}while(0)
static int bad;
static Process supervisor;
static PolarisDriver d;
static unsigned sends,calls,received,console_calls,starts;
static u64 work=10,console_pid=31,console_inc=41,challenge;
static bool busy=true;
static bool adopting,reserving;
static unsigned layout_calls;
static unsigned readonly_calls;
Process *process_kernel(void){return &supervisor;}
bool timer_initialized(void){return bad!=20;}
u32 timer_frequency(void){return bad==21 ? 0 : 100;}
bool managed_service_start_ex(ManagedService *s,const ManagedServiceSpec *p,const ManagedServiceLaunchExtras *e){
 CHECK(reserving&&s==&d.service&&p->path&&e->startup_argument_count==2&&e->borrowed_mapping.size==d.runtime.bytes&&e->borrowed_mapping.physical_base==d.runtime.cpu_base);
 CHECK(e->startup_arguments[0]==0x23000000000ULL&&e->startup_arguments[1]==d.runtime.gpu_address);++starts;
 s->state=MANAGED_SERVICE_RUNNING;s->program.process.id=21;return true;
}
bool managed_service_connect_kernel(ManagedService *s,ManagedServiceConnection *c){
 CHECK(reserving&&s==&d.service&&c==&d.connection);c->incarnation=51;return true;
}
ManagedServiceState managed_service_state(ManagedService *s){return s->state;}
ManagedServiceStopResult managed_service_stop_bounded(ManagedService *s){(void)s;CHECK(0);return MANAGED_SERVICE_STOP_FAILED;}
bool program_instance_needs_cleanup(const ProgramInstance *p){(void)p;return false;}
u64 managed_service_process_id(ManagedService *s){return bad==22 ? 0 : s->program.process.id;}
bool managed_service_idle(ManagedService *s){(void)s;return !busy;}
bool program_borrowed_set_writable(ProgramInstance *p,u64 pid,bool rw){CHECK(p==&d.service.program&&pid==d.process_id&&!rw);++readonly_calls;return bad!=37;}
bool managed_service_call(ManagedService *s,const ManagedServiceConnection *c,const IpcMessage *q,IpcMessage *r){
 CHECK(s==&d.service&&c==&d.connection&&q->word_count==4);
 if(reserving&&q->words[0]==0x60000000FULL){
  CHECK(!d.layout_ready&&q->words[1]==((u64)d.runtime.layout.width|((u64)d.runtime.layout.height<<32))&&q->words[2]==((u64)d.runtime.layout.stride_pixels|((u64)d.runtime.layout.pixel_format<<32))&&q->words[3]==d.runtime.bytes);
  ++layout_calls;++calls;memset(r,0,sizeof(*r));r->word_count=4;r->words[0]=POLARIS_NATIVE_REPLY;r->words[1]=51;r->words[2]=15;r->words[3]=d.runtime.layout.required_bytes;
  if(bad==50)r->word_count=3;if(bad==51)r->words[0]^=1;if(bad==52)r->words[1]^=1;
  if(bad==53)r->words[2]^=1;if(bad==54)r->words[3]^=4096;return bad!=55;
 }
 if(adopting){
  CHECK(q->words[0]==POLARIS_NATIVE_HEADER(POLARIS_NATIVE_RETAINED)&&q->words[1]==123&&!q->words[2]&&!q->words[3]);++calls;
  memset(r,0,sizeof(*r));r->word_count=4;r->words[0]=POLARIS_NATIVE_REPLY;r->words[1]=c->incarnation;r->words[2]=POLARIS_NATIVE_RETAINED;r->words[3]=123;
  if(bad==30)r->word_count=3;if(bad==31)r->words[0]^=1;if(bad==32)r->words[1]^=1;
  if(bad==33)r->words[2]^=1;if(bad==34)r->words[3]^=1;return bad!=35;
 }
 CHECK(q->words[0]==POLARIS_NATIVE_HEADER(POLARIS_NATIVE_PING));
 CHECK(q->words[1]==challenge&&!q->words[2]&&!q->words[3]);++calls;
 memset(r,0,sizeof(*r));r->word_count=4;r->words[0]=POLARIS_NATIVE_REPLY;r->words[1]=c->incarnation;
 r->words[2]=d.role;r->words[3]=q->words[1];
 if(bad==1)r->word_count=3;if(bad==2)r->words[0]^=1;if(bad==3)r->words[1]^=1;
 if(bad==4)r->words[2]^=1;if(bad==5)r->words[3]^=1;return bad!=6;
}
bool managed_service_send_oneway(ManagedService *s,const ManagedServiceConnection *c,const IpcMessage *q){
 CHECK(s==&d.service&&c==&d.connection&&q->word_count==4);
 CHECK(q->words[0]==POLARIS_NATIVE_HEADER(POLARIS_NATIVE_TEST_SPIN)||q->words[0]==POLARIS_NATIVE_HEADER(POLARIS_NATIVE_TEST_FAULT));
 CHECK(q->words[1]==d.role&&!q->words[2]&&!q->words[3]);challenge=(u32)q->words[0];++sends;return bad!=16;
}
bool ipc_receive_blocking_for(Process *p,CapabilityHandle cap,IpcMessage *r,u64 timeout){
 CHECK(p==&supervisor&&cap==d.connection.receive_handle&&timeout==200);++received;
 memset(r,0,sizeof(*r));r->word_count=4;r->words[0]=POLARIS_NATIVE_REPLY;r->words[1]=d.connection.incarnation;
 r->words[2]=challenge;r->words[3]=d.role;
 if(bad==10)r->word_count=3;if(bad==11)r->words[0]^=1;if(bad==12)r->words[1]^=1;
 if(bad==13)r->words[2]^=1;if(bad==14)r->words[3]^=1;return bad!=15;
}
bool system_console_running(void){return bad!=23;}
u64 system_console_process_id(void){return console_pid;}
u64 system_console_incarnation(void){return console_inc;}
u64 system_console_portal_write_count(void){return work;}
bool system_console_putchar(char c){
 CHECK(c=='.');++console_calls;if(bad!=25)++work;if(bad==26)++console_pid;if(bad==27)++console_inc;return bad!=24;
}
int main(void){
 PolarisDriver fresh={0};ProgramBorrowedMappingSpec mapping={0};
 mapping.physical_base=0x50000000;mapping.size=0x300000;mapping.virtual_base=POLARIS_NATIVE_FB_VA;mapping.flags=VM_UNCACHED;
 PolarisHardwareProfile forged=*polaris_profile_qualified();
 const PolarisHardwareProfile *bad_profile[3]={0,(const PolarisHardwareProfile*)1,&forged};
 for(unsigned n=0;n<3;++n)CHECK(!polaris_driver_reserve_profile(&fresh,1,bad_profile[n],&mapping));
 mapping.physical_base=0xFFFFFFFFFFFFF000ULL;
 CHECK(!polaris_driver_reserve_profile(&fresh,1,polaris_profile_qualified(),&mapping));
 PolarisPlaneWitness witness={0};PolarisProgramPlan plan;
 for(unsigned n=0;n<13;++n){
  CHECK(polaris_surface_runtime_init(polaris_profile_qualified(),0x50000000,0x300000,&fresh.runtime));
  fresh.layout_ready=true;
  if(n==0)fresh.runtime.profile=(const PolarisHardwareProfile*)1;if(n==1)++fresh.runtime.cpu_base;
  if(n==2)++fresh.runtime.bytes;if(n==3)++fresh.runtime.gpu_address;if(n==4)++fresh.runtime.pipe;
  if(n==5)++fresh.runtime.crtc_control;if(n==6)fresh.runtime.cpu_base=0xFFFFFFFFFFFFF000ULL;
  if(n==7)++fresh.runtime.layout.width;if(n==8)++fresh.runtime.layout.height;if(n==9)++fresh.runtime.layout.stride_pixels;
  if(n==10)fresh.runtime.layout.pixel_format=0;if(n==11)++fresh.runtime.layout.backing_bytes;if(n==12)++fresh.runtime.layout.required_bytes;
  unsigned before=calls;CHECK(!polaris_driver_plan(&fresh,1,&witness,&plan)&&calls==before);
 }
 puts("PASS: actual driver rejects forged profile/overflow before service launch; corrupt runtime refused before RPC.");
 memset(&d,0,sizeof(d));d.process_id=d.service.program.process.id=21;d.service.state=MANAGED_SERVICE_RUNNING;
 d.connection.incarnation=51;d.connection.receive_handle=61;
 for(d.role=1;d.role<=2;++d.role){
   for(unsigned n=0;n<3;++n){bad=0;challenge=n==2 ? ~0ULL : n;CHECK(polaris_driver_ping(&d,challenge));}
   for(bad=1;bad<=6;++bad){challenge=0x123456789ABCDEF0ULL;unsigned before=calls;CHECK(!polaris_driver_ping(&d,challenge)&&calls==before+1);}
   for(unsigned spin=0;spin<2;++spin){
     bad=0;CHECK(polaris_driver_diagnostic(&d,spin!=0));
     for(bad=10;bad<=16;++bad){unsigned before=sends,reads=received;CHECK(!polaris_driver_diagnostic(&d,spin!=0)&&sends==before+1&&received==reads+(bad==16 ? 0U : 1U));}
   }
 }
 for(bad=20;bad<=22;++bad){unsigned before=sends;CHECK(!polaris_driver_diagnostic(&d,true)&&sends==before);}
 d.role=1;PolarisDriverProgress p;bad=0;
 CHECK(polaris_driver_console_progress(&d,true,&p)&&p.writes_after==p.writes_before+1);
 busy=false;unsigned before=console_calls;CHECK(!polaris_driver_console_progress(&d,true,&p)&&console_calls==before);busy=true;
 for(bad=22;bad<=27;++bad){before=console_calls;CHECK(!polaris_driver_console_progress(&d,true,&p));CHECK(console_calls==before+(bad>=24 ? 1U : 0U));}
 bad=0;CHECK(!polaris_driver_ping(0,1)&&!polaris_driver_diagnostic(0,true)&&!polaris_driver_console_progress(0,true,&p));
 CHECK(polaris_surface_runtime_init(polaris_profile_qualified(),0x50000000,0x300000,&d.runtime));d.layout_ready=true;
 adopting=true;busy=false;d.role=1;d.process_id=d.service.program.process.id;bad=0;
 d.program_attempted=d.retained_only=false;CHECK(polaris_driver_attach_retained(&d,123)&&d.retained_only&&d.program_attempted);
 unsigned count=calls;CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count);
 for(bad=30;bad<=35;++bad){d.program_attempted=d.retained_only=false;count=calls;CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count+1&&d.retained_only&&d.program_attempted);CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count+1);}
 bad=37;d.program_attempted=d.retained_only=false;count=calls;CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count&&d.retained_only&&d.program_attempted);
 bad=0;d.program_attempted=d.retained_only=false;count=calls;d.role=2;CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count&&!d.program_attempted);d.role=1;busy=true;CHECK(!polaris_driver_attach_retained(&d,123)&&calls==count&&!d.program_attempted);busy=false;
 CHECK(!polaris_driver_attach_retained(&d,0)&&calls==count&&!d.program_attempted);
 puts("PASS: actual retained-entry RPC,six malformed/failed acknowledgements,whole-range RO guard failure,role/busy/zero/duplicate guards;attempt consumed before transport,no replay.");
 adopting=false;reserving=true;challenge=0;mapping.physical_base=0x50000000;
 for(unsigned role=1;role<=2;++role)for(unsigned scenario=0;scenario<7;++scenario){
  bad=scenario?49+(int)scenario:0;memset(&d,0,sizeof(d));calls=layout_calls=0;
  bool accepted=polaris_driver_reserve(&d,role,&mapping);CHECK(accepted==!scenario&&d.layout_ready==!scenario&&calls==2&&layout_calls==1);
  unsigned before=calls;CHECK(!polaris_driver_reserve(&d,role,&mapping)&&calls==before);
  if(scenario){CHECK(!polaris_driver_plan(&d,1,&witness,&plan)&&!polaris_driver_draw(&d)&&!polaris_driver_attach_retained(&d,123)&&calls==before);}
 }
 puts("PASS: actual kernel layout admission for both roles;six malformed/failed layout ACKs each;exact geometry/stride/format/bytes;failed readiness blocks plan/draw/adoption;no same-process retry.");
 for(unsigned role=1;role<=2;++role)for(unsigned scenario=0;scenario<7;++scenario){
  PolarisSurfaceRuntime target;CHECK(polaris_surface_target_init(polaris_profile_qualified(),0x800000,0x1234567800ULL,640ULL|(480ULL<<32),672,0x140000,&target));
  mapping.physical_base=0x800000;mapping.size=0x140000;mapping.flags=0;
  bad=scenario?49+(int)scenario:0;memset(&d,0,sizeof(d));calls=layout_calls=0;
  CHECK(polaris_driver_reserve_target(&d,role,&target,&mapping)==!scenario);
  CHECK(d.layout_ready==!scenario&&calls==2&&layout_calls==1&&d.runtime.kind==POLARIS_SURFACE_DESCRIBED);
  target.cpu_base=0;target.gpu_address=0;target.layout.width=1;
  CHECK(d.runtime.cpu_base==0x800000&&d.runtime.gpu_address==0x1234567800ULL&&d.runtime.layout.width==640);
  unsigned before=calls;CHECK(!polaris_driver_reserve_target(&d,role,&target,&mapping)&&calls==before);
  CHECK(!polaris_driver_attach_retained(&d,123)&&calls==before);
 }
 bad=0;
 for(unsigned n=0;n<12;++n){
  PolarisSurfaceRuntime target;CHECK(polaris_surface_target_init(polaris_profile_qualified(),0x800000,0x1234567800ULL,640ULL|(480ULL<<32),672,0x140000,&target));
  mapping.physical_base=0x800000;mapping.size=0x140000;mapping.virtual_base=POLARIS_NATIVE_FB_VA;mapping.flags=0;memset(&d,0,sizeof(d));
  if(n==0)++mapping.physical_base;if(n==1)mapping.size-=4096;if(n==2)++mapping.virtual_base;
  if(n==3)mapping.flags=VM_WRITE;if(n==4)target.kind=POLARIS_SURFACE_QUALIFIED;
  if(n==5)target.profile=(const PolarisHardwareProfile*)1;if(n==6)++target.gpu_address;
  if(n==7)++target.layout.required_bytes;if(n==8)target.reserved=1;
  if(n==9)d.service.state=MANAGED_SERVICE_RUNNING;
  unsigned before=starts;CHECK(!polaris_driver_reserve_target(&d,n==10?0:n==11?3:1,&target,&mapping)&&starts==before);
 }
 puts("PASS: described targets copied before launch;variable address/geometry/pitch/format/backing for both roles;12 prelaunch refusals;14 exact or malformed ACK cases;retained physical entry refused;no GPU authority.");
 puts("PASS: actual heartbeat challenge/role/incarnation replies,12 forged/failed heartbeat cases,28 malformed/failed diagnostic ACK cases,no replay,missing timer/PID,exact independent console work and peer/identity/progress refusals; no hardware.");
 return 0;
}
