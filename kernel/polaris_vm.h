#ifndef JAOS_POLARIS_VM_H
#define JAOS_POLARIS_VM_H
#include "polaris_memory_map.h"

/* Diagnostic configuration inventory only. No table walk, VRAM access,
 * ownership, completion or allocation authority follows from these values. */
#define POLARIS_VM_FIELDS 25U
#define POLARIS_VM_SAMPLE_FIELDS (POLARIS_MEMORY_FIELDS+POLARIS_VM_FIELDS)
#define POLARIS_VM_LOADS (12U+2U*POLARIS_VM_SAMPLE_FIELDS)
#define POLARIS_VM_PAGE 0x1000U
typedef enum {
    POLARIS_VM_L2_CONTROL=0, POLARIS_VM_CONTEXT0_CONTROL,
    POLARIS_VM_CONTEXT1_CONTROL, POLARIS_VM_START, POLARIS_VM_END,
    POLARIS_VM_SYSTEM_LOW, POLARIS_VM_SYSTEM_HIGH, POLARIS_VM_SYSTEM_DEFAULT,
    POLARIS_VM_FAULT_DEFAULT, POLARIS_VM_BASE0
} PolarisVmField;
typedef struct {
    PolarisMemoryMap memory;
    u32 raw[POLARIS_VM_FIELDS];
} PolarisVmObservation;
bool polaris_vm_offset(u32 field,u64 bar_bytes,u32 *out);
/* Prefix checks apply before touching the VM configuration registers. */
bool polaris_vm_prefix(const u32 values[6]);
bool polaris_vm_memory_prefix(const BootInfo*,const BootDisplayBar*,const u32*,bool second);
bool polaris_vm_decode(const BootInfo*,const BootDisplayBar*,const u32*,PolarisVmObservation*);
void polaris_vm_capture(const BootInfo*);
#endif
