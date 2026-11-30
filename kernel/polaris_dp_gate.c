#include "polaris_dp_gate.h"
#include "lib.h"
enum {BEFORE,DISABLE,BLANK,BLANK_WAIT,RESET,POST_RESET,START,POST_START,CLEAR,POST_CLEAR,PRIME,SOURCE,ENABLE,POST_ENABLE,BASELINE,VERIFY,VERIFY_WAIT,DONE};
bool polaris_dp_gate_init(PolarisDpGate *g,const PolarisHardwareProfile *p,bool restore){
 if(!g)return false;k_memset(g,0,sizeof(*g));if(!polaris_profile_valid(p))return false;
 g->profile=p;g->restore=restore;g->initialized=true;return true;
}
static bool known(const PolarisDpGate *g,u32 f,u32 v){
 const u32 *p=g->profile->dp.original;
 switch(f){
 case 0:return (v&~(POLARIS_STREAM_ENABLE_MASK|POLARIS_STREAM_STATUS_MASK|POLARIS_DP_KEEPOUT_MASK))==(p[0]&~(POLARIS_STREAM_ENABLE_MASK|POLARIS_STREAM_STATUS_MASK));
 case 1:return v<=1;
 case 2:return (v&~POLARIS_STREAM_DIG_START_MASK)==p[2];
 case 3:case 4:return v==p[f];
 case 5:return v==g->profile->pipeline.crtc_control;
 case 6:return v<=0xFFFFFFU;
 default:return false;
 }
}
bool polaris_dp_gate_step(PolarisDpGate *g,const PolarisDpIo *io,u64 tag,u64 payload,u32 *out){
 if(!out)return false;*out=0;
 if(!g || !g->initialized || g->poisoned || g->result.complete)return false;
 if(!polaris_profile_valid(g->profile) || !io || !io->admitted || !io->read || !io->write || !io->wait ||
  g->sequence>=POLARIS_DP_MESSAGES || (tag>>32)!=(u64)g->sequence+1 || payload>0xFFFFFFFFULL)goto fail;
 u32 op=POLARIS_DP_READ,f=0,value=0;
 switch(g->state){
 case BEFORE:case VERIFY:f=g->field;break;
 case DISABLE:op=POLARIS_DP_WRITE;value=g->initial[0]&~POLARIS_STREAM_ENABLE_MASK;break;
 case RESET:op=POLARIS_DP_WRITE;f=1;value=1;break;
 case START:op=POLARIS_DP_WRITE;f=2;value=g->profile->dp.original[2]|POLARIS_STREAM_DIG_START_MASK;break;
 case CLEAR:op=POLARIS_DP_WRITE;f=1;break;
 case ENABLE:op=POLARIS_DP_WRITE;value=g->stream|POLARIS_STREAM_ENABLE_MASK;break;
 case POST_RESET:case POST_CLEAR:f=1;break;
 case POST_START:f=2;break;
 case PRIME:op=POLARIS_DP_WAIT;f=1;break;
 case BLANK_WAIT:case VERIFY_WAIT:op=POLARIS_DP_WAIT;break;
 case BASELINE:f=6;break;
 case BLANK:case SOURCE:case POST_ENABLE:break;
 default:goto fail;
 }
 if(((tag>>16)&0xFFFFU)!=op || (tag&0xFFFFU)!=f || payload!=value || !io->admitted(io->context))goto fail;
 ++g->sequence; /* Consume before all effects;never replay ambiguous IO. */
 if(op==POLARIS_DP_WRITE){
  ++g->result.write_attempts;if(!io->write(io->context,f,value))goto fail;
  switch(g->state){case DISABLE:g->state=BLANK;break;case RESET:g->state=POST_RESET;break;case START:g->state=POST_START;break;case CLEAR:g->state=POST_CLEAR;break;default:g->state=POST_ENABLE;break;}return true;
 }
 if(op==POLARIS_DP_WAIT){
  ++g->result.waits;if(!io->wait(io->context,g->state==PRIME))goto fail;
  if(g->state==PRIME){g->primed=true;g->state=SOURCE;}
  else {g->state=g->state==BLANK_WAIT?BLANK:VERIFY;g->field=0;}return true;
 }
 ++g->result.read_attempts;if(!io->read(io->context,f,&value) || value==~0U || !known(g,f,value))goto fail;
 ++g->result.reads;
 switch(g->state){
 case BEFORE:
  if(!g->restore && f<5 && value!=g->profile->dp.original[f])goto fail;
  g->initial[f]=value;if(++g->field==7){g->field=0;g->state=DISABLE;}break;
 case BLANK:
  ++g->result.blank_polls;
  if((value&~(POLARIS_STREAM_STATUS_MASK|POLARIS_DP_KEEPOUT_MASK))!=(g->profile->dp.original[0]&~(POLARIS_STREAM_STATUS_MASK|POLARIS_STREAM_ENABLE_MASK)))goto fail;
  if(!(value&POLARIS_STREAM_STATUS_MASK))g->state=RESET;
  else {if(g->result.blank_polls>=POLARIS_DP_POLLS)goto fail;g->state=BLANK_WAIT;}break;
 case POST_RESET:if(value!=1)goto fail;g->state=START;break;
 case POST_START:g->state=CLEAR;break;
 case POST_CLEAR:if(value)goto fail;g->state=PRIME;break;
 case SOURCE:if(!g->primed || (value&~POLARIS_DP_KEEPOUT_MASK)!=(g->profile->dp.original[0]&~(POLARIS_STREAM_STATUS_MASK|POLARIS_STREAM_ENABLE_MASK)))goto fail;g->stream=value;g->state=ENABLE;break;
 case POST_ENABLE:if(!(value&POLARIS_STREAM_ENABLE_MASK))goto fail;g->state=BASELINE;break;
 case BASELINE:g->baseline=value;g->state=VERIFY;g->field=0;break;
 case VERIFY:
  if(!f){++g->result.verify_polls;if(!(value&POLARIS_STREAM_ENABLE_MASK))goto fail;g->stream=value;}
  if(f==1 && value)goto fail;
  if(++g->field==7){
   u32 delta=(value-g->baseline)&0xFFFFFFU;if(delta>512)goto fail;
   if(delta>=2 && (g->stream&POLARIS_STREAM_STATUS_MASK)){g->result.frame_delta=delta;g->result.complete=true;g->state=DONE;}
   else {if(g->result.verify_polls>=POLARIS_DP_POLLS)goto fail;g->state=VERIFY_WAIT;}
  }break;
 default:goto fail;
 }
 *out=value;return true;
fail:g->poisoned=true;*out=0;return false;
}
