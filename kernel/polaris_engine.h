#ifndef JAOS_POLARIS_ENGINE_H
#define JAOS_POLARIS_ENGINE_H
#include "polaris_vm.h"

#define POLARIS_ENGINE_FIELDS 8U
#define POLARIS_ENGINE_PAGES 4U
#define POLARIS_ENGINE_SAMPLE_FIELDS (POLARIS_VM_SAMPLE_FIELDS+POLARIS_ENGINE_FIELDS)
#define POLARIS_ENGINE_LOADS (12U+2U*POLARIS_ENGINE_SAMPLE_FIELDS)
typedef enum {
    POLARIS_ENGINE_GRBM=0, POLARIS_ENGINE_GRBM2, POLARIS_ENGINE_CP_ME,
    POLARIS_ENGINE_CP_MEC, POLARIS_ENGINE_RLC, POLARIS_ENGINE_SRBM2,
    POLARIS_ENGINE_SDMA0, POLARIS_ENGINE_SDMA1
} PolarisEngineField;
enum {
    POLARIS_ENGINE_GFX_IDLE=1U, POLARIS_ENGINE_SDMA_IDLE=2U,
    POLARIS_ENGINE_GFX_HALTED=4U, POLARIS_ENGINE_MEC_HALTED=8U,
    POLARIS_ENGINE_SDMA0_HALTED=16U, POLARIS_ENGINE_SDMA1_HALTED=32U,
    POLARIS_ENGINE_RLC_DISABLED=64U
};
/* Sample flags describe selected fields at two instants. They do not prove
 * completion, ownership, an idle interval or that every GPU engine is stopped. */
typedef struct {
    PolarisVmObservation vm;
    u32 raw[2][POLARIS_ENGINE_FIELDS];
    u32 flags[2],changed_mask;
} PolarisEngineObservation;
bool polaris_engine_offset(u32 field,u64 bar_bytes,u32 *out);
bool polaris_engine_page(u32 index,u32 *out);
bool polaris_engine_memory_prefix(const BootInfo*,const BootDisplayBar*,const u32*,bool second);
bool polaris_engine_vm_prefix(const u32*,bool second);
bool polaris_engine_decode(const BootInfo*,const BootDisplayBar*,const u32*,PolarisEngineObservation*);
void polaris_engine_capture(const BootInfo*);
#endif
