#ifndef JAOS_POLARIS_SURFACES_H
#define JAOS_POLARIS_SURFACES_H
#include "polaris_memory_map.h"
#include "amd_polaris_registers.h"

/* Kernel-only diagnostic selectors. No syscall or native-driver ABI changes. */
enum {
    POLARIS_SURFACE_SECONDARY_LOW=POLARIS_DISPLAY_REGISTER_COUNT,
    POLARIS_SURFACE_SECONDARY_HIGH,
    POLARIS_SURFACE_CURSOR_CONTROL,
    POLARIS_SURFACE_CURSOR_LOW,
    POLARIS_SURFACE_CURSOR_HIGH,
    POLARIS_SURFACE_CURSOR_SIZE,
    POLARIS_SURFACE_FIELDS
};
#define POLARIS_SURFACE_SAMPLE (4U+6U*POLARIS_SURFACE_FIELDS)
#define POLARIS_SURFACE_LOADS (12U+2U*POLARIS_SURFACE_SAMPLE)
enum {
    POLARIS_SURFACE_RUNNING=1U, POLARIS_SURFACE_GRAPHICS=2U,
    POLARIS_SURFACE_CURSOR=4U, POLARIS_SURFACE_UNRESOLVED=8U
};
typedef struct {u64 gpu,offset,bytes;bool present,in_aperture;} PolarisSurfaceRange;
typedef struct {
    u32 raw[POLARIS_SURFACE_FIELDS],flags;
    PolarisSurfaceRange primary,secondary,cursor;
} PolarisSurfacePipe;
/* Conservative diagnostic ranges, never a free-space map. Cursor ranges use
 * the full 128x128x4-byte bound rather than guessing pitch from CUR_SIZE.
 * Unrecognized active geometry stays unresolved, with all raw words retained.
 * Disabled pipelines are still inventoried; no idle/completion proof follows. */
typedef struct {
    PolarisMemoryMap memory;
    PolarisSurfacePipe pipes[6];
    u32 unresolved_mask;
} PolarisSurfacesObservation;
bool polaris_surfaces_offset(u32 pipe,u32 field,u64 bar_bytes,u32 *out);
bool polaris_surfaces_decode(const BootInfo*,const BootDisplayBar*,const u32*,PolarisSurfacesObservation*);
void polaris_surfaces_capture(const BootInfo*);
/* Retained validated snapshot only; never performs GPU reads or resets admission. */
void polaris_surfaces_data(const char *args);
#endif
