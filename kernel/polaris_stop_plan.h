#ifndef JAOS_KERNEL_POLARIS_STOP_PLAN_H
#define JAOS_KERNEL_POLARIS_STOP_PLAN_H
#include "polaris_inventory.h"
#include "polaris_profile.h"
#include "../include/polaris_stop_plan.h"
/* Independently decode the complete joint record, then describe the original
 * board's four stopped-but-enabled planes. Never clears planner blockers.
 * Output aliases are refused without mutation; disjoint failures clear output.
 * No capture, assignment, mapping, access, allocation or ownership changes. */
bool polaris_stop_plan_build(const PolarisHardwareProfile*,const BootInfo*,const BootDisplayBar*,
    const u32*,const u64*,u32 rom_bytes,PolarisStopPlan*);
#endif
