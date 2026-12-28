#ifndef JAOS_POLARIS_MEMORY_PLAN_H
#define JAOS_POLARIS_MEMORY_PLAN_H
#include "polaris_reservation.h"
#include "polaris_surfaces.h"
#include "polaris_engine.h"

/* Diagnostic union of independently validated observations. No IO, arena,
 * allocation, mapping, device pin retirement or ownership grant. Matching raw
 * values cannot prove that separate captures describe one interval. */
#define POLARIS_MEMORY_PLAN_RANGES (3U+6U*3U)
enum {
    POLARIS_PLAN_NO_OWNERSHIP=1U, POLARIS_PLAN_NO_COMPLETION=2U,
    POLARIS_PLAN_SCRATCH_UNPLACED=4U, POLARIS_PLAN_OTHER_CLIENTS=8U,
    POLARIS_PLAN_SEPARATE_OBSERVATIONS=16U,
    POLARIS_PLAN_UNRESOLVED_SURFACES=32U, POLARIS_PLAN_ENGINE_STATE=64U
};
/* Sources are contributors to the merged range, not owners of every byte. */
#define POLARIS_PLAN_LOW_SOURCE 1U
#define POLARIS_PLAN_FIRMWARE_SOURCE 2U
#define POLARIS_PLAN_DRIVER_SOURCE 4U
#define POLARIS_PLAN_SURFACE_SOURCE(pipe,kind) (1U<<(3U+(pipe)*3U+(kind)))
typedef struct {u64 offset,bytes;u32 sources,reserved;} PolarisMemoryPlanRange;
typedef struct {
    PolarisMemoryMap memory;
    PolarisMemoryPlanRange excluded[POLARIS_MEMORY_PLAN_RANGES];
    u64 driver_offset,driver_bytes,candidate_offset,candidate_bytes;
    u32 exclusion_count,source_count,blockers,unresolved_pipes,driver_rule;
    u32 engine_flags[2],engine_changed_mask;
} PolarisMemoryPlan;
/* Exact fixed-size kernel inputs, not a userspace ABI. Output must be disjoint
 * from inputs. Invalid observations clear disjoint output; aliases are refused
 * without writing. Candidate is only a gap among KNOWN exclusions. Unresolved
 * display ranges or unsatisfactory engine samples suppress it completely.
 * Permanent blockers cannot be cleared through this interface. */
bool polaris_memory_plan_build(const BootInfo*,const BootDisplayBar*,
    const u32 reservation[POLARIS_RESERVATION_LOADS],
    const u32 surfaces[POLARIS_SURFACE_LOADS],
    const u32 engines[POLARIS_ENGINE_LOADS],
    const u64 rom[POLARIS_ROM_MEMORY_WORDS],u32 rom_bytes,PolarisMemoryPlan*);
#endif
