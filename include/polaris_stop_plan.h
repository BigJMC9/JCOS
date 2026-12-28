#ifndef JAOS_POLARIS_STOP_PLAN_H
#define JAOS_POLARIS_STOP_PLAN_H
#include "amd_polaris_registers.h"

/* Software proposal only. No native opcode, MMIO grant or physical provider.
 * These missing witnesses cannot be supplied by a stable inventory or CRC. */
#define POLARIS_STOP_PLAN_VERSION 1U
#define POLARIS_STOP_NEEDS_POWER 1U
#define POLARIS_STOP_NEEDS_UPDATE 2U
#define POLARIS_STOP_NEEDS_EXCLUSIVE 4U
#define POLARIS_STOP_NEEDS_RECOVERY 8U
#define POLARIS_STOP_NEEDS_DRAIN 16U
#define POLARIS_STOP_REQUIREMENTS 31U
#define POLARIS_STOP_FIELDS 21U
typedef struct {
    JcosU32 version,profile_id,dce_version,active_pipe,target_mask;
    JcosU32 source_crc,requirements,memory_blockers;
    JcosU32 expected[6][POLARIS_STOP_FIELDS];
} PolarisStopPlan;
#endif
