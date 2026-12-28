#include "polaris_pipe_state_test.h"
#include "polaris_pipe_state.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
typedef struct {u32 reads,admissions,fail_read,fail_admit,ones;bool wrong;} Model;
static u32 source[84],output[84];
static Model model;
static void fixture(void){
 k_memset(&model,0,sizeof(model));model.fail_read=model.fail_admit=model.ones=~0U;
 for(u32 n=0;n<84;++n){u32 p=n%42;source[n]=p<18?(p%3==0?1:0):
  (p-18)%4==0?((p-18)/4?0x80400310U:0x80410311U):(p-18)%4==1?1:0;}
}
static bool admit(void *v){Model *m=v;return m->admissions++!=m->fail_admit;}
static bool read(void *v,u32 pipe,PolarisPipeStateField f,u32 *out){
 Model *m=v;u32 n=m->reads++,p=n%42;
 if(n>=84 || pipe!=(p<18?p/3:(p-18)/4) || (u32)f!=(p<18?p%3:3+(p-18)%4)){m->wrong=true;return false;}
 if(n==m->fail_read)return false;*out=n==m->ones?~0U:source[n];return true;
}
static bool collect(u32 *n){PolarisPipeStateIo io;io.context=&model;io.admit=admit;io.read=read;return polaris_pipe_state_collect(&io,output,n);}
static bool zero(const void *v,usize n){for(usize i=0;i<n;++i)if(((const u8*)v)[i])return false;return true;}
bool polaris_pipe_state_test(void){
 u32 attempts,pipe;PolarisPipeStateField field;PolarisPipeStateObservation o;
 fixture();CHECK(collect(&attempts) && attempts==84 && model.reads==84 && model.admissions==85 && !model.wrong);
 CHECK(polaris_pipe_state_decode(output,&o) && !o.changed_power_mask && !o.changed_display_mask && o.stopped_enabled_mask[0]==62 && !o.update_busy_mask[0]);
 for(u32 n=0;n<84;++n){
  fixture();model.fail_read=n;CHECK(!collect(&attempts) && attempts==n+1 && model.reads==n+1 && !model.wrong && zero(output,sizeof(output)));
  fixture();model.ones=n;CHECK(!collect(&attempts) && attempts==n+1 && zero(output,sizeof(output)));
  fixture();source[n]=~0U;CHECK(!polaris_pipe_state_decode(source,&o) && zero(&o,sizeof(o)));
 }
 for(u32 n=0;n<=84;++n){fixture();model.fail_admit=n;CHECK(!collect(&attempts) && attempts==n && model.reads==n && zero(output,sizeof(output)));}
 for(u32 p=0;p<6;++p)for(u32 f=0;f<7;++f){
  fixture();u32 n=f<3?p*3+f:18+p*4+f-3;source[n+42]^=1;
  CHECK(polaris_pipe_state_decode(source,&o));CHECK((f<3?o.changed_power_mask:o.changed_display_mask)==(1U<<p));
 }
 fixture();source[0]|=2;source[1]|=2;source[2]|=0x04000000U;source[21]=0x10001;
 CHECK(polaris_pipe_state_decode(source,&o) && o.reserved_power_mask[0]==1 && o.update_busy_mask[0]==1);
 source[21]|=16;CHECK(polaris_pipe_state_decode(source,&o) && o.update_unknown_mask[0]==1);
 const u32 base[6]={0x1A00,0x1C00,0x1E00,0x4000,0x4200,0x4400};
 for(u32 p=0;p<6;++p)for(u32 f=0;f<7;++f){
  u32 off=0,expected=f<3?0xB00+p*12+f*4:(base[p]+(f==3?0x19C:f==4?0:f==5?0x66:0x11))*4;
  CHECK(polaris_pipe_state_offset(p,(PolarisPipeStateField)f,0x40000,&off) && off==expected);
  CHECK(!polaris_pipe_state_offset(p,(PolarisPipeStateField)f,expected+3,&off) && !off);
 }
 u32 off;CHECK(!polaris_pipe_state_offset(6,0,0x40000,&off) && !off && !polaris_pipe_state_offset(0,(PolarisPipeStateField)7,0x40000,&off));
 CHECK(!polaris_pipe_state_select(84,&pipe,&field) && !pipe && !field);
 fixture();PolarisPipeStateIo io;io.context=&model;io.admit=admit;io.read=read;
 CHECK(!polaris_pipe_state_collect(&io,output,output) && !model.reads);
 CHECK(!polaris_pipe_state_decode(source,(PolarisPipeStateObservation*)source));
 CHECK(!polaris_pipe_state_decode(0,&o) && zero(&o,sizeof(o)));
 PolarisPipeStateRecord r,copy;k_memset(&r,0,sizeof(r));u32 crc;
 CHECK(!polaris_pipe_state_record_copy(&r,output,&crc) && !crc && zero(output,sizeof(output)));
 fixture();CHECK(polaris_pipe_state_record_publish(&r,source));k_memcpy(&copy,&r,sizeof(r));
 CHECK(polaris_pipe_state_record_copy(&r,output,&crc) && crc==polaris_pipe_state_crc(source));
 CHECK(!polaris_pipe_state_record_publish(&r,source) && !polaris_pipe_state_record_copy(&copy,output,&crc));
 CHECK(!polaris_pipe_state_record_copy(&r,r.words,&crc));
 for(u32 n=0;n<84;++n){r.words[n]^=1;CHECK(!polaris_pipe_state_record_copy(&r,output,&crc) && !crc && zero(output,sizeof(output)));r.words[n]^=1;}
 r.crc^=1;CHECK(!polaris_pipe_state_record_copy(&r,output,&crc));
 return true;
}
