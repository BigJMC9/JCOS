#include "polaris_pipe_state.h"
#include "amd_polaris_registers.h"
#include "lib.h"
static bool apart(const void *a,usize an,const void *b,usize bn){
 usize x=(usize)a,y=(usize)b;return a && b && x<=~(usize)0-an && y<=~(usize)0-bn && (x+an<=y || y+bn<=x);
}
bool polaris_pipe_state_select(u32 n,u32 *pipe,PolarisPipeStateField *field){
 if(!pipe || !field || !apart(pipe,sizeof(*pipe),field,sizeof(*field)))return false;
 *pipe=0;*field=0;if(n>=POLARIS_PIPE_STATE_LOADS)return false;
 n%=POLARIS_PIPE_STATE_SAMPLE;
 if(n<18){*pipe=n/3;*field=(PolarisPipeStateField)(n%3);}
 else{n-=18;*pipe=n/4;*field=(PolarisPipeStateField)(3+n%4);}return true;
}
bool polaris_pipe_state_offset(u32 pipe,PolarisPipeStateField field,u64 bytes,u32 *out){
 if(!out)return false;*out=0;if(pipe>=6 || (u32)field>=7)return false;
 u32 n=0;
 if(field<=POLARIS_PIPE_PG_STATUS)n=4U*(0x2C0U+3U*pipe+(u32)field);
 else if(field==POLARIS_PIPE_UPDATE)return jcos_polaris_witness_offset(pipe,POLARIS_WITNESS_UPDATE,bytes,out);
 else if(field==POLARIS_PIPE_CURSOR){
  if(!jcos_polaris_register_offset(pipe,POLARIS_REG_GRPH_ENABLE,bytes,&n))return false;n+=0x198U;
 }else if(!jcos_polaris_register_offset(pipe,field==POLARIS_PIPE_CRTC?POLARIS_REG_CRTC_CONTROL:POLARIS_REG_GRPH_ENABLE,bytes,&n))return false;
 if(bytes<4 || n>bytes-4)return false;*out=n;return true;
}
u32 polaris_pipe_state_crc(const u32 *v){
 if(!v)return 0;u32 c=~0U;
 for(u32 n=0;n<84;++n)for(u32 byte=0;byte<4;++byte){c^=(v[n]>>(8*byte))&255U;for(u32 bit=0;bit<8;++bit)c=(c>>1)^((c&1U)?0xEDB88320U:0U);}return ~c;
}
bool polaris_pipe_state_collect(const PolarisPipeStateIo *io,u32 *v,u32 *attempts){
 if(!apart(v,84*sizeof(u32),attempts,sizeof(*attempts)) ||
    (io && (!apart(v,84*sizeof(u32),io,sizeof(*io)) || !apart(attempts,sizeof(*attempts),io,sizeof(*io)))))return false;
 *attempts=0;k_memset(v,0,84*sizeof(u32));if(!io || !io->admit || !io->read)return false;
 for(u32 n=0;n<84;++n){u32 pipe;PolarisPipeStateField field;
  if(!io->admit(io->context) || !polaris_pipe_state_select(n,&pipe,&field))goto fail;
  ++*attempts;if(!io->read(io->context,pipe,field,&v[n]) || v[n]==~0U)goto fail;
 }
 if(io->admit(io->context))return true;
fail:k_memset(v,0,84*sizeof(u32));return false;
}
bool polaris_pipe_state_decode(const u32 *v,PolarisPipeStateObservation *out){
 if(!out || (v && !apart(out,sizeof(*out),v,84*sizeof(u32))))return false;
 k_memset(out,0,sizeof(*out));if(!v)return false;
 for(u32 n=0;n<84;++n){u32 pipe;PolarisPipeStateField field;
  if(v[n]==~0U || !polaris_pipe_state_select(n,&pipe,&field)){k_memset(out,0,sizeof(*out));return false;}
  out->raw[n/42][pipe][field]=v[n];
 }
 for(u32 sample=0;sample<2;++sample)for(u32 pipe=0;pipe<6;++pipe){
  const u32 *p=out->raw[sample][pipe];u32 bit=1U<<pipe;
  if((p[0]&~1U) || (p[1]&~1U) || (p[2]&0x0C000000U))out->reserved_power_mask[sample]|=bit;
  if(p[6]&(POLARIS_GRPH_MODE_UPDATE_PENDING_MASK|POLARIS_GRPH_SURFACE_UPDATE_PENDING_MASK|POLARIS_GRPH_UPDATE_LOCK_MASK))out->update_busy_mask[sample]|=bit;
  if(p[6]&~0x1000FU)out->update_unknown_mask[sample]|=bit;
  if(!(p[3]&(POLARIS_CRTC_MASTER_EN_MASK|POLARIS_CRTC_CURRENT_MASTER_EN_STATE_MASK)) && p[4]==1 && !(p[5]&1U))out->stopped_enabled_mask[sample]|=bit;
  if(sample)for(u32 f=0;f<7;++f)if(p[f]!=out->raw[0][pipe][f]){
   if(f<3)out->changed_power_mask|=bit;else out->changed_display_mask|=bit;
  }
 }
 return true;
}
bool polaris_pipe_state_record_publish(PolarisPipeStateRecord *r,const u32 *v){
 if(!apart(r,sizeof(*r),v,84*sizeof(u32)))return false;
 for(usize n=0;n<sizeof(*r);++n)if(((const u8*)r)[n])return false;
 for(u32 n=0;n<84;++n)if(v[n]==~0U)return false;
 k_memcpy(r->words,v,sizeof(r->words));r->crc=polaris_pipe_state_crc(v);r->self=r;r->published=true;return true;
}
bool polaris_pipe_state_record_copy(const PolarisPipeStateRecord *r,u32 *v,u32 *crc){
 if(!apart(v,84*sizeof(u32),crc,sizeof(*crc)) || (r && (!apart(r,sizeof(*r),v,84*sizeof(u32)) || !apart(r,sizeof(*r),crc,sizeof(*crc)))))return false;
 k_memset(v,0,84*sizeof(u32));*crc=0;
 if(!r || r->self!=r || !r->published || r->crc!=polaris_pipe_state_crc(r->words))return false;
 k_memcpy(v,r->words,sizeof(r->words));*crc=r->crc;return true;
}
