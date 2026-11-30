/* Production Ring3 command loop with transport/exit doubles;no device access. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "../../user/lib/syscall.h"
#include "../../include/program_startup.h"
#include "../../include/scanout_layout.h"
#include "../../include/polaris_native_protocol.h"
#ifndef POLARIS_NATIVE_ROLE
#define POLARIS_NATIVE_ROLE 1U
#endif
#define CHECK(x) do{if(!(x)){fprintf(stderr,"layout protocol case%d line%d %s\n",test,__LINE__,#x);exit(1);}}while(0)
extern void jcos_main(const JcosProgramStartup*);
static jmp_buf done;static JcosIpcMessage requests[24],replies[24];static unsigned count,reads,writes;static int test;
int jcos_ipc_receive_blocking(JcosCapabilityHandle cap,JcosIpcMessage *m){CHECK(cap==111&&reads<count);*m=requests[reads++];return 1;}
int jcos_ipc_send_blocking(JcosCapabilityHandle cap,const JcosIpcMessage *m){CHECK(cap==222&&writes<24&&m->word_count==4);replies[writes++]=*m;return 1;}
__attribute__((noreturn)) void jcos_thread_exit(void){longjmp(done,1);}
static void push(unsigned op,JcosU64 a,JcosU64 b,JcosU64 c){JcosIpcMessage *q=&requests[count++];memset(q,0,sizeof(*q));q->word_count=4;q->words[0]=POLARIS_NATIVE_HEADER(op);q->words[1]=a;q->words[2]=b;q->words[3]=c;}
int main(void){
 for(test=0;test<17;++test){
  JcosProgramStartup s={0};s.magic=JCOS_PROGRAM_STARTUP_MAGIC;s.version=1;s.size=sizeof(s);s.capability_count=2;s.argument_count=3;
  s.capabilities[0]=111;s.capabilities[1]=222;s.arguments[0]=51;s.arguments[1]=POLARIS_NATIVE_FB_VA;s.arguments[2]=0xF400000000ULL;
  count=reads=writes=0;memset(replies,0,sizeof(replies));
  JcosU64 g=1024ULL|(768ULL<<32),p=1024ULL|(1ULL<<32),b=0x300000;
  if(test==1)g=768ULL<<32;if(test==2)g=1024;if(test==3)p=1023ULL|(1ULL<<32);if(test==4)p=1024ULL|(2ULL<<32);
  if(test==5)b=0x2FFFFF;if(test==6)b=JCOS_SCANOUT_MAX_BYTES+1;if(test==7)p=~0ULL;if(test==8)g=~0ULL;
  if(test==9)s.arguments[2]=(1ULL<<40)-256;if(test==10)s.arguments[2]=1;
  if(test==11)s.arguments[2]=1ULL<<40;if(test==12)s.argument_count=4;if(test==13)s.capability_count=1;
  if(test==14)s.flags=1;if(test==15)s.arguments[1]+=4096;
  push(POLARIS_NATIVE_CONFIG,100,100ULL|(110ULL<<32),0x20); /* refused before layout */
  push(POLARIS_NATIVE_LAYOUT,g,p,b);
  push(POLARIS_NATIVE_LAYOUT,1024ULL|(768ULL<<32),1024ULL|(1ULL<<32),0x300000); /* duplicate,or invalid retry */
  push(POLARIS_NATIVE_CONFIG,100,100ULL|(110ULL<<32),0x20);
  push(POLARIS_NATIVE_PING,123,0,0);push(POLARIS_NATIVE_STOP,0,0,0);
  if(test==16)requests[0].words[0]=(5ULL<<32)|POLARIS_NATIVE_PING;
  if(!setjmp(done))jcos_main(&s);
  if(test==16){CHECK(reads==1&&!writes);continue;}
  if(test>=10){CHECK(!reads&&!writes);continue;}
  CHECK(reads==count&&writes==count);for(unsigned i=0;i<writes;++i)CHECK(replies[i].words[0]==POLARIS_NATIVE_REPLY&&replies[i].words[1]==51);
  CHECK(!replies[0].words[2]&&!replies[0].words[3]);CHECK(!replies[2].words[2]&&!replies[2].words[3]);
  if(!test){CHECK(replies[1].words[2]==POLARIS_NATIVE_LAYOUT&&replies[1].words[3]==0x300000&&replies[3].words[2]==100);}
  else{CHECK(!replies[1].words[2]&&!replies[1].words[3]&&!replies[3].words[2]&&!replies[3].words[3]);}
  CHECK(replies[4].words[2]==POLARIS_NATIVE_ROLE&&replies[4].words[3]==123);
 }
 puts("PASS: actual Ring3 layout protocol;17 valid/invalid/startup/old-version cases,pre-layout CONFIG refused,immutable first attempt,duplicate/change/retry denied,heartbeat preserved;no GPU IO.");return 0;
}
