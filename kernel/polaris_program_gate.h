#ifndef JA_OS_POLARIS_PROGRAM_GATE_H
#define JA_OS_POLARIS_PROGRAM_GATE_H
#include "polaris_program.h"
#include "polaris_rebind_protocol.h"
typedef struct {
    PolarisProgramResult result;
    u64 gpu_address;
    u32 crtc;
    u32 state,field,sequence,flip,update,baseline;
    bool initialized,poisoned;
} PolarisProgramGate;
bool polaris_program_gate_init(PolarisProgramGate *gate,PolarisProgramPlan *plan);
/* Kernel-selected staged software target; not exposed in the Ring3 protocol.
 * The physical MMIO effector independently retains its fixed-address gate. */
bool polaris_program_gate_init_target(PolarisProgramGate*,PolarisProgramPlan*);
bool polaris_program_gate_step(PolarisProgramGate *gate,const PolarisProgramIo *io,
    u64 tag,u64 payload,u32 *out);
#endif
