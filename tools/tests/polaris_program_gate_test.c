#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/polaris_program_gate.h"
#include "../../user/drivers/amd_polaris_plane.h"
#include "../../user/drivers/amd_polaris_program.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"gate mode%u tamper%d bit%u line%d: %s\n",mode,tamper,bit,__LINE__,#x);exit(1);}}while(0)
static u32 mode,bit;
static int tamper=-1;
static bool payload_bit;
static u64 target_gpu=0xF400000000ULL;
static bool described;
static bool switching;
static u64 current_gpu=0xABCDEF0000ULL;
static int fail_at=-1;
typedef struct {PolarisProgramGate gate;u64 live;u32 requests,reads,writes,waits,frame,io_attempts;bool denied;} Model;
static Model m;
static PolarisProgramPlan plan(void) {
 PolarisProgramPlan p;memset(&p,0,sizeof(p));
 p.incarnation=11;p.observation_id=13;p.gpu_address=target_gpu;p.crtc=0x80410311;
 p.witness.values[0][1]=p.witness.values[1][1]=0x20;
 p.witness.values[0][2]=100;p.witness.values[1][2]=110;
 PolarisDisplayObservation o={0};o.surface_gpu_address=p.gpu_address;o.linear_span_bytes=0x300000;
 o.surface_width=o.pitch_pixels=1024;o.surface_height=768;o.depth=2;o.array_mode=1;
 for(u32 i=0;i<5;++i){u32 v;CHECK(polaris_plane_recipe_step(&o,&p.witness,0,i,&p.tags[i],&v));p.values[i]=v;}
 return p;
}
static bool admitted(void *p){return !((Model*)p)->denied;}
static bool read_io(void *p,PolarisRebindRead f,u32 *v) {
 Model *s=p;++s->reads;if((int)s->io_attempts++==fail_at)return false;
 switch(f){
 case POLARIS_REBIND_LOW:*v=(u32)s->live^((mode==5 || (mode==7&&s->writes==2))?1U:0U);break;
 case POLARIS_REBIND_HIGH:*v=(u32)(s->live>>32)^(mode==6?1U:0U);break;
 case POLARIS_REBIND_CRTC:*v=0x80410311;break;
 case POLARIS_REBIND_UPDATE:*v=mode==1&&!s->waits&&s->writes?POLARIS_GRPH_SURFACE_UPDATE_PENDING_MASK:0;break;
 case POLARIS_REBIND_FLIP:*v=0x20;break;
 case POLARIS_REBIND_FRAME:
  if(mode!=3)s->frame=(s->frame+(mode==4&&s->writes&&s->reads>8?513:3))&POLARIS_CRTC_FRAME_COUNT_MASK;
  *v=s->frame;break;
 default:return false;
 }
 return true;
}
static bool write_io(void *p,PolarisDisplayRegister f,u32 v){
 Model *s=p;CHECK(s->writes<2 && f==(s->writes?POLARIS_REG_PRIMARY_LOW:POLARIS_REG_PRIMARY_HIGH) && v==(s->writes?(u32)target_gpu:(u32)(target_gpu>>32)));
 s->live=s->writes?(s->live&0xFFFFFFFF00000000ULL)|v:((u64)v<<32)|(u32)s->live;
 ++s->writes;return (int)s->io_attempts++!=fail_at;
}
static bool wait_io(void *p){Model *s=p;++s->waits;return (int)s->io_attempts++!=fail_at;}
static int exchange(void *p,JcosU32 operation,JcosU32 field,JcosU32 value,JcosU32 *out){
 Model *s=p;u64 tag=POLARIS_REBIND_TAG(s->requests+1,operation,field),payload=value;
 bool corrupt=(int)s->requests==tamper;++s->requests;
 if(corrupt){if(payload_bit)payload^=1ULL<<bit;else tag^=1ULL<<bit;}
 PolarisProgramIo io={s,admitted,write_io,read_io,wait_io};
 u32 before=s->reads+s->writes+s->waits;
 bool ok=polaris_program_gate_step(&s->gate,&io,tag,payload,out);
 if(corrupt){CHECK(!ok&&!*out&&s->gate.poisoned&&before==s->reads+s->writes+s->waits);
  CHECK(!polaris_program_gate_step(&s->gate,&io,POLARIS_REBIND_TAG(s->requests,operation,field),value,out));}
 return ok;
}
static int run(void){
 memset(&m,0,sizeof(m));m.frame=mode==2?0xFFFFF9:100;m.live=switching?current_gpu:target_gpu;
 PolarisProgramPlan p=plan();CHECK((switching?polaris_program_gate_init_switch(&m.gate,&p,current_gpu):described?polaris_program_gate_init_target(&m.gate,&p):polaris_program_gate_init(&m.gate,&p))&&p.consumed);
 PolarisUserProgramIo io={&m,exchange};u32 delta=~0U;
 int ok=switching?polaris_user_program_switch(&io,current_gpu,target_gpu,0x20,&delta):described?polaris_user_program_target(&io,target_gpu,0x20,&delta):polaris_user_program(&io,0x20,&delta);
 CHECK(m.writes<=2&&m.gate.result.write_attempts==m.writes&&m.gate.result.reads<=m.reads);
 if(ok){CHECK(m.gate.result.complete&&delta==m.gate.result.frame_delta&&delta>=2&&delta<=512);
  u32 out=1;PolarisProgramIo k={&m,admitted,write_io,read_io,wait_io};unsigned before=m.reads;
  CHECK(!polaris_program_gate_step(&m.gate,&k,1,0,&out)&&!out&&m.reads==before);}
 else {CHECK(!delta);
  if(m.gate.poisoned){
   u32 out=1,before=m.reads+m.writes+m.waits;PolarisProgramIo k={&m,admitted,write_io,read_io,wait_io};
   CHECK(!polaris_program_gate_step(&m.gate,&k,POLARIS_REBIND_TAG(m.requests+1,POLARIS_REBIND_READ,0),0,&out)&&!out&&before==m.reads+m.writes+m.waits);
  }
 }
 return ok;
}
int main(void){
 for(mode=0;mode<6;++mode){tamper=-1;CHECK(run()==(mode<3));
  if(mode==3)CHECK(m.gate.result.polls==64&&m.waits==63&&m.requests==POLARIS_REBIND_MESSAGES);}
 mode=0;
 for(tamper=0;tamper<16;++tamper)for(bit=0;bit<64;++bit)for(unsigned which=0;which<2;++which){payload_bit=which!=0;CHECK(!run());}
 tamper=-1;
 for(unsigned row=0;row<2;++row)for(unsigned i=0;i<5;++i)for(bit=0;bit<64;++bit){
  PolarisProgramPlan p=plan();if(row)p.values[i]^=1ULL<<bit;else p.tags[i]^=1ULL<<bit;
  PolarisProgramGate g;CHECK(!polaris_program_gate_init(&g,&p)&&p.consumed);
 }
 puts("PASS: real Ring3 sequencer/independent kernel gate;pending/wrap/exhaustion and bad-state paths;2048 request-tag/payload bit refusals before IO;640 plan corruptions;no replay or device access.");
 described=true;const u64 targets[]={0x1234567800ULL,0xF401000000ULL,0x1FFFFF0000ULL,0xABCDEF0000ULL};
 for(unsigned n=0;n<4;++n){
  target_gpu=targets[n];tamper=-1;mode=0;CHECK(run());
  PolarisProgramPlan p=plan();PolarisProgramGate g;CHECK(!polaris_program_gate_init(&g,&p)&&p.consumed);
  for(tamper=6;tamper<8;++tamper)for(bit=0;bit<64;++bit)for(unsigned which=0;which<2;++which){payload_bit=which!=0;CHECK(!run());}
 }
 tamper=-1;
 for(unsigned n=0;n<4;++n){
  PolarisProgramPlan p=plan();p.gpu_address=n==0?0:n==1?0x1234567801ULL:n==2?1ULL<<40:(1ULL<<40)-256;
  PolarisProgramGate g;CHECK(!polaris_program_gate_init_target(&g,&p)&&p.consumed);
 }
 puts("PASS: four staged 40-bit target addresses,nonzero low/high words;1024 additional request corruptions refused;fixed physical entry still rejects every staged address;invalid address bounds refused;no IO authority.");
 switching=true;
 for(unsigned n=0;n<4;++n){
  target_gpu=targets[n];current_gpu=targets[(n+1)%4];
  for(mode=0;mode<8;++mode){CHECK(run()==(mode<3));
   if(mode==3)CHECK(m.gate.result.polls==64&&m.waits==63&&m.requests==POLARIS_REBIND_MESSAGES);
   if(mode==5||mode==6)CHECK(!m.writes&&m.live==current_gpu);
   if(mode==7)CHECK(m.writes==2&&!m.gate.result.complete);
  }
  mode=0;
  for(fail_at=0;fail_at<16;++fail_at){CHECK(!run()&&m.gate.poisoned&&m.io_attempts==(u32)fail_at+1);}
  fail_at=-1;
  for(tamper=0;tamper<16;++tamper)for(bit=0;bit<64;++bit)for(unsigned which=0;which<2;++which){payload_bit=which!=0;CHECK(!run());}
  tamper=-1;
 }
 for(unsigned n=0;n<4;++n){
  u64 invalid=n==0?0:n==1?target_gpu:n==2?1ULL<<40:0x1234567801ULL;
  PolarisProgramPlan p=plan();PolarisProgramGate g;CHECK(!polaris_program_gate_init_switch(&g,&p,invalid)&&p.consumed);
  PolarisUserProgramIo io={&m,exchange};unsigned before=m.requests;u32 delta=~0U;
  CHECK(!polaris_user_program_switch(&io,invalid,target_gpu,0x20,&delta)&&!delta&&m.requests==before);
 }
 puts("PASS: distinct current/destination transitions across four address pairs;pre-store source checks,posted destination checks,pending/wrap/64-poll exhaustion;64 ambiguous IO failures and8192 request corruptions;no replay or storage-retirement authority.");
 return 0;
}
