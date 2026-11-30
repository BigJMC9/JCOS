#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/polaris_dp_gate.h"
#include "../../kernel/tests/polaris_dp_ram.h"
#include "../../kernel/tests/polaris_vtotal_actual_fixture.h"
#include "../../user/drivers/amd_polaris_dp.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"DP line%d mode%u request%u: %s\n",__LINE__,mode,m.requests,#x);exit(1);}}while(0)
typedef struct {PolarisDpRam ram;PolarisDpGate gate;u32 requests;} Model;
static Model m;static u32 mode,fail_at=~0U,tamper=~0U,bit,where,restore;
static bool admit(void *c){(void)c;return mode!=8;}
static bool read_io(void *c,u32 f,u32 *out){
 Model *s=c;bool ok=polaris_dp_ram_read(&s->ram,f,out);
 if(mode==2 && f==0 && s->ram.writes==1)*out|=0x10000;
 if(mode==3 && f==0 && s->ram.writes==5)*out&=~0x10000U;
 if(mode==4 && f==6)*out=100;
 if(mode==5 && f==6 && s->ram.reads>16)*out=700;
 if(mode==6 && f==2 && s->ram.writes==3)*out^=1;
 if(mode==7)*out=~0U;
 if(mode==10 && f==0 && s->ram.writes==1)*out^=1U<<bit;
 return ok;
}
static bool write_io(void *c,u32 f,u32 v){return polaris_dp_ram_write(&((Model*)c)->ram,f,v);}
static bool wait_io(void *c,bool prime){return polaris_dp_ram_wait(&((Model*)c)->ram,prime);}
static int exchange(void *c,JcosU32 op,JcosU32 f,JcosU32 payload,JcosU32 *out){
 Model *s=c;u32 n=s->requests++;u64 tag=POLARIS_DP_TAG(n+1,op,f),v=payload;
 if(n==tamper){if(where)v^=1ULL<<bit;else tag^=1ULL<<bit;}
 PolarisDpIo k={s,admit,read_io,write_io,wait_io};u32 before=s->ram.reads+s->ram.writes+s->ram.waits;
 bool ok=polaris_dp_gate_step(&s->gate,&k,tag,v,out);
 if(n==tamper){CHECK(!ok&&!*out&&s->gate.poisoned&&before==s->ram.reads+s->ram.writes+s->ram.waits);}
 if(n==fail_at)return 0;
 return ok;
}
static int run(void){
 memset(&m,0,sizeof(m));polaris_dp_ram_init(&m.ram);m.ram.self_clear=mode==1;m.ram.keepout=mode==9;
 CHECK(polaris_dp_gate_init(&m.gate,polaris_profile_qualified(),restore));
 PolarisUserDpIo u={&m,exchange};u32 delta;int ok=polaris_user_dp(&u,restore,&delta);
 CHECK(!m.ram.violation&&m.ram.writes<=5&&m.gate.result.write_attempts==m.ram.writes);
 if(ok)CHECK(delta>=2&&delta<=512&&m.gate.result.complete&&delta==m.gate.result.frame_delta);
 else CHECK(!delta);
 return ok;
}
int main(void){
 for(restore=0;restore<2;++restore){for(mode=0;mode<10;++mode)CHECK(run()==(mode<2 || mode==9));
  mode=0;CHECK(run());u32 messages=m.requests;CHECK(messages<=177);
  for(tamper=0;tamper<messages;++tamper)for(where=0;where<2;++where)for(bit=0;bit<64;++bit)CHECK(!run());tamper=~0U;
  for(fail_at=0;fail_at<messages;++fail_at)CHECK(!run());fail_at=~0U;
 }
 mode=10;for(restore=0;restore<2;++restore)for(bit=0;bit<32;++bit){if(bit==16||bit==20)continue;CHECK(!run()&&m.ram.writes==1&&m.gate.poisoned);}
 mode=0;restore=1;
 const u32 field[5]={0,1,2,1,0},value[5]={0x10200,1,0x1000400,0,0x100201};
 for(u32 prefix=0;prefix<=5;++prefix){
  memset(&m,0,sizeof(m));polaris_dp_ram_init(&m.ram);m.ram.keepout=true;
  for(u32 n=0;n<prefix;++n){if(n==4)m.ram.primed=true;CHECK(polaris_dp_ram_write(&m.ram,field[n],value[n]));}
  m.ram.writes=0;CHECK(polaris_dp_gate_init(&m.gate,polaris_profile_qualified(),true));
  PolarisUserDpIo u={&m,exchange};u32 delta;CHECK(polaris_user_dp(&u,1,&delta)&&m.ram.writes==5&&!m.ram.violation);
 }
 u32 snapshot[96];polaris_vtotal_actual_fixture(snapshot);const u32 tail[5]={0x10201,0,0x1000000,0,2};
 for(u32 n=0;n<10;++n)snapshot[86+n]=tail[n%5];CHECK(jcos_polaris_dp_snapshot_admitted(snapshot,96));
 for(u32 n=86;n<96;++n)for(bit=0;bit<32;++bit){snapshot[n]^=1U<<bit;CHECK(!jcos_polaris_dp_snapshot_admitted(snapshot,96));snapshot[n]^=1U<<bit;}
 PolarisHardwareProfile copy=*polaris_profile_qualified();const PolarisHardwareProfile *bad[3]={0,(void*)1,&copy};
 for(u32 n=0;n<3;++n)CHECK(!polaris_dp_gate_init(&m.gate,bad[n],0));
 puts("POLARIS DP: PASS;observed0x100200 keepout transition and preservation;independent Ring3 sequencer/kernel gate;five ordered stores;blank/FIFO/prime/enable safety;all6 interrupted primary prefixes restored;self-clearing START;frame wrap;16-poll exhaustion;readback/status/frame/clock failures;every request bit and transport boundary;320 retained tail bit corruptions;forged profiles;RAM only.");return 0;
}
