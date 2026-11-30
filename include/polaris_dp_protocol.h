#ifndef JCOS_POLARIS_DP_PROTOCOL_H
#define JCOS_POLARIS_DP_PROTOCOL_H
#include "polaris_stream_protocol.h"
#define POLARIS_DP_REQUEST 0x5044504300000001ULL
#define POLARIS_DP_RESPONSE 0x5044504300000002ULL
#define POLARIS_DP_READ 1U
#define POLARIS_DP_WRITE 2U
#define POLARIS_DP_WAIT 3U
#define POLARIS_DP_POLLS 16U
#define POLARIS_DP_MESSAGES 177U
#define POLARIS_DP_PRIME_TICKS 3U
#define POLARIS_DP_MAX_TIMER_HZ 1000U
/* Named dynamic hardware field;preserve it,never treat it as clearable. */
#define POLARIS_DP_KEEPOUT_MASK 0x100000U
static inline int jcos_polaris_dp_stream_known(JcosU32 v){return (v&~(0x10001U|POLARIS_DP_KEEPOUT_MASK))==0x200U;}
#define POLARIS_DP_TAG(seq,op,field) (((JcosU64)(seq)<<32)|((JcosU64)(op)<<16)|(field))
/* READ: stream,FIFO,frontend,update lock,update mode,CRTC,frame (0..6).
 * WRITE: stream,FIFO,frontend (0..2),five stores per round only.
 * WAIT field0=poll tick;field1=at least3 PIT ticks for priming. At <=1kHz
 * this conservatively exceeds100us,including pending IRQ delivery;not a
 * microsecond API or bus timeout. One primary and one fresh rescue round.
 * Rescue reestablishes blank/status0 before resetting FIFO from any known
 * interrupted prefix. Stream stores only toggle ENABLE in an observed known
 * word,preserving STATUS and CHANGE_KEEPOUT. Never changes M/N,timings,update mode,link or clocks. */
static inline int jcos_polaris_dp_snapshot_admitted(const JcosU32 *v,JcosU32 count){
 if(!v || count!=POLARIS_STREAM_VALUES || !jcos_polaris_vtotal_snapshot_admitted(v,86))return 0;
 const JcosU32 expected[5]={0x10201U,0,0x01000000U,0,2};
 for(JcosU32 i=0;i<10;++i)if(v[86+i]!=expected[i%5])return 0;
 return 1;
}
#endif
