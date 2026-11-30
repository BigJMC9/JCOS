#ifndef JAOS_POLARIS_RESERVATION_H
#define JAOS_POLARIS_RESERVATION_H
#include "polaris_memory_map.h"
#include "polaris_rom_protocol.h"

#define POLARIS_RESERVATION_LOADS 24U
#define POLARIS_VGA_CONTROL_BYTE 0x330U
#define POLARIS_VIEWPORT_SIZE_BYTE 0x6D74U
#define POLARIS_VGA_RESERVE_BYTES (9ULL*1024*1024)
#define POLARIS_CANDIDATE_ALIGNMENT (16ULL*1024*1024)
#define POLARIS_RESERVE_NO_OWNERSHIP 1U
#define POLARIS_RESERVE_NO_DEVICE_COMPLETION 2U
/* A declared placement rule is not a live placement/ownership witness. */
#define POLARIS_RESERVE_SCRATCH_UNPLACED 4U
#define POLARIS_RESERVATION_EXCLUSIONS 3U
typedef enum {
    POLARIS_DRIVER_ACCESS_NONE=0,
    POLARIS_DRIVER_ACCESS_BEFORE_FIRMWARE=1,
    POLARIS_DRIVER_ACCESS_VRAM_TAIL=2,
    POLARIS_DRIVER_ACCESS_APERTURE_TAIL=3
} PolarisDriverAccessRule;
typedef struct {u64 offset,bytes;} PolarisReservationRange;
/* Planning data only. Driver rule is an exclusion inferred from ATOM1.5 Note3,
 * not an observed allocation. Candidate offsets are not free-space or mapping grants.
 * The constant blockers deliberately prevent physical allocator admission. */
typedef struct {
    PolarisMemoryMap memory;
    u64 pre_os_bytes,low_reserved_bytes,firmware_offset,firmware_bytes;
    u64 driver_request_bytes,driver_offset,candidate_offset,candidate_bytes;
    PolarisReservationRange exclusions[POLARIS_RESERVATION_EXCLUSIONS];
    u32 vga_control,viewport,blockers,exclusion_count;
    u32 driver_rule,reserved;
} PolarisReservationPlan;
/* Six CRTC controls, two [four memory fields,VGA,viewport] samples, six CRTC
 * controls. Only the original stable single CRTC0 configuration is accepted. */
bool polaris_reservation_decode(const BootInfo*,const BootDisplayBar*,
    const u32 values[POLARIS_RESERVATION_LOADS],const u64 rom[POLARIS_ROM_MEMORY_WORDS],
    u32 rom_bytes,PolarisReservationPlan*);
bool polaris_reservation_prefix_admitted(const u32 controls[6]);
void polaris_reservation_capture(const BootInfo*);
#endif
