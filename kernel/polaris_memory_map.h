#ifndef JAOS_POLARIS_MEMORY_MAP_H
#define JAOS_POLARIS_MEMORY_MAP_H
#include "types.h"
#include "boot_info.h"
#include "boot_display.h"

/* A read-only observation, never a free-space map or an allocation grant.
 * CONFIG_MEMSIZE is MiB. MC_VM_FB_OFFSET stays raw: its APU interpretation
 * must not be applied to the qualified discrete GPU. End is exclusive. */
#define POLARIS_MEMORY_FIELDS 4U
#define POLARIS_MEMORY_SAMPLES 8U
#define POLARIS_MEMORY_SIZE_BYTE 0x5428U
#define POLARIS_MEMORY_FB_OFFSET_BYTE 0x2068U
typedef enum {
    POLARIS_MEMORY_MC_FB=0, POLARIS_MEMORY_HDP,
    POLARIS_MEMORY_SIZE, POLARIS_MEMORY_FB_OFFSET
} PolarisMemoryField;
typedef struct {
    u64 installed_bytes, gpu_start, gpu_end, hdp_start;
    u64 aperture_cpu, aperture_bytes, gop_offset, gop_bytes;
    u32 raw_fb_offset, reserved;
} PolarisMemoryMap;
bool polaris_memory_map_decode(const BootInfo*,const BootDisplayBar*,
    const u32 samples[POLARIS_MEMORY_SAMPLES],PolarisMemoryMap*);
void polaris_memory_map_capture(const BootInfo*);
#endif
