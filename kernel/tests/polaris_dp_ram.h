#ifndef JAOS_POLARIS_DP_RAM_H
#define JAOS_POLARIS_DP_RAM_H
#include "types.h"
/* Test-only device model;status follows enable,START can self-clear,frame wraps.
 * It rejects FIFO reset before blank and enabling before an acknowledged wait. */
typedef struct {u32 reg[5],frame,writes,reads,waits;bool primed,violation,self_clear,keepout;} PolarisDpRam;
static inline void polaris_dp_ram_init(PolarisDpRam *r){
 r->reg[0]=0x10201;r->reg[1]=0;r->reg[2]=0x1000000;r->reg[3]=0;r->reg[4]=2;
 r->frame=0xFFFFF9;r->writes=r->reads=r->waits=0;r->primed=r->violation=r->self_clear=r->keepout=false;
}
static inline bool polaris_dp_ram_read(void *c,u32 f,u32 *out){
 PolarisDpRam *r=c;++r->reads;if(f<5)*out=r->reg[f];else if(f==5)*out=0x80410311;
 else if(f==6){r->frame=(r->frame+3)&0xFFFFFF;*out=r->frame;}else return false;return true;
}
static inline bool polaris_dp_ram_write(void *c,u32 f,u32 value){
 PolarisDpRam *r=c;
 if(f>=3 || (f==1 && value && (r->reg[0]&0x10001)) ||
    (f==0 && (value&1) && (!r->primed || r->reg[1]))) {r->violation=true;return false;}
 if(f==0){r->reg[0]=(value&~0x10000U)|((value&1)?0x10000U:0)|((r->keepout && !(value&1))?0x100000U:0);if(!(value&1))r->primed=false;}
 else r->reg[f]=f==2&&r->self_clear?value&~0x400U:value;
 ++r->writes;return true;
}
static inline bool polaris_dp_ram_wait(void *c,bool prime){PolarisDpRam *r=c;++r->waits;if(prime)r->primed=true;return true;}
#endif
