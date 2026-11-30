#ifndef JAOS_POLARIS_DP_GATE_H
#define JAOS_POLARIS_DP_GATE_H
#include "polaris_profile.h"
#include "polaris_dp_protocol.h"
typedef struct {void *context;bool (*admitted)(void*);bool (*read)(void*,u32,u32*);bool (*write)(void*,u32,u32);bool (*wait)(void*,bool);} PolarisDpIo;
typedef struct {u32 write_attempts,read_attempts,reads,blank_polls,verify_polls,waits,frame_delta;bool complete;} PolarisDpResult;
typedef struct {
 const PolarisHardwareProfile *profile;PolarisDpResult result;
 u32 state,field,sequence,initial[7],baseline,stream;
 bool restore,initialized,poisoned,primed;
} PolarisDpGate;
bool polaris_dp_gate_init(PolarisDpGate*,const PolarisHardwareProfile*,bool);
bool polaris_dp_gate_step(PolarisDpGate*,const PolarisDpIo*,u64,u64,u32*);
#endif
