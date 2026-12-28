#ifndef JAOS_SCANOUT_MEMORY_H
#define JAOS_SCANOUT_MEMORY_H
#include "types.h"

/* Kernel-only offset bookkeeping. This module never maps, touches or frees
 * physical storage. A trusted provider must establish arena ownership and all
 * exclusions independently before using OWNED. There is no physical provider
 * for the current RX570. An aperture size or ROM declaration is not ownership.
 * Callers serialize each arena; storage must remain at its original address.
 * Output storage must be disjoint from arena metadata. Aliased outputs are
 * refused without writing; other failed outputs are cleared. */
#define SCANOUT_MEMORY_BLOCKS 32U
#define SCANOUT_MEMORY_EXCLUSIONS 16U
#define SCANOUT_MEMORY_PINS 64U
typedef enum { SCANOUT_MEMORY_IMPORTED=1, SCANOUT_MEMORY_OWNED=2 } ScanoutMemoryOrigin;
typedef enum { SCANOUT_MEMORY_LIVE=1, SCANOUT_MEMORY_QUARANTINED=2 } ScanoutMemoryState;
typedef enum { SCANOUT_MEMORY_CPU_PIN=1, SCANOUT_MEMORY_DEVICE_PIN=2 } ScanoutMemoryPinKind;
typedef struct { u64 offset,bytes; } ScanoutMemoryRange;
typedef struct { u64 id,offset,bytes; u32 origin,state; } ScanoutMemoryBlock;
typedef struct { u64 id,block,owner; u32 kind,reserved; } ScanoutMemoryPin;
typedef struct ScanoutMemoryArena {
    const struct ScanoutMemoryArena *self;
    u64 id,bytes;
    u32 origin,exclusion_count;
    u32 closed,reserved;
    ScanoutMemoryRange exclusions[SCANOUT_MEMORY_EXCLUSIONS];
    ScanoutMemoryBlock blocks[SCANOUT_MEMORY_BLOCKS];
    ScanoutMemoryPin pins[SCANOUT_MEMORY_PINS];
} ScanoutMemoryArena;
typedef struct {
    u64 arena_id,id,offset,bytes;
    u32 origin,state,cpu_pins,device_pins;
} ScanoutMemoryView;

/* Zero-initialized retained storage only. Sort/merge overlapping or adjacent
 * exclusions; malformed input leaves the entire arena unchanged. Offsets are
 * relative to a provider's arena, never CPU physical or GPU addresses. */
bool scanout_memory_init(ScanoutMemoryArena*,u64 bytes,ScanoutMemoryOrigin,
    const ScanoutMemoryRange *excluded,u32 count);
bool scanout_memory_valid(const ScanoutMemoryArena*);
/* IMPORTED is permanently retained, including after all pins disappear.
 * OWNED allocation uses bounded first fit and power-of-two byte alignment.
 * Neither returned ID is an address/mapping/device capability. */
bool scanout_memory_import(ScanoutMemoryArena*,u64 offset,u64 bytes,u64 *id);
bool scanout_memory_allocate(ScanoutMemoryArena*,u64 bytes,u64 alignment,u64 *id);
bool scanout_memory_lookup(const ScanoutMemoryArena*,u64 id,ScanoutMemoryView*);
bool scanout_memory_free(ScanoutMemoryArena*,u64 id);
bool scanout_memory_pin(ScanoutMemoryArena*,u64 id,ScanoutMemoryPinKind,u64 owner,u64 *ticket);
/* CPU pins end after actual alias removal. Device pins end only after a trusted
 * provider independently proves completion; process exit/unmapping is not that
 * proof. No userspace ABI exposes these methods. Quarantine forbids device
 * unpin, new pins and free. There is deliberately no reset/unquarantine API. */
bool scanout_memory_unpin(ScanoutMemoryArena*,u64 id,u64 ticket,ScanoutMemoryPinKind,u64 owner);
bool scanout_memory_quarantine(ScanoutMemoryArena*,u64 id);
/* Device-wide failure closes the arena permanently and quarantines all blocks.
 * This complements device/assignment revocation; it is not DMA isolation. */
bool scanout_memory_quarantine_arena(ScanoutMemoryArena*);
bool scanout_memory_destroy(ScanoutMemoryArena*);

/* Backing for an existing, independently validated physical mapping.
 * This describes CPU page geometry/cache policy, not GPU translation or free
 * VRAM. Imported backing has a permanent device pin with no release operation. The
 * caller must serialize all operations (Program uses UP IRQ exclusion).
 * Initialize zeroed, immovable storage; never clear a live backing/lease. */
typedef struct {
    ScanoutMemoryArena arena;
    u64 block,device_pin,physical_base,bytes;
    bool uncached;
} ScanoutMemoryBacking;
typedef struct ScanoutMemoryCpuLease {
    const struct ScanoutMemoryCpuLease *self;
    ScanoutMemoryBacking *backing;
    u64 arena_id,block,ticket,owner,physical_base,bytes;
} ScanoutMemoryCpuLease;
bool scanout_memory_backing_init(ScanoutMemoryBacking*,u64 physical_base,u64 bytes,bool uncached);
/* Trusted provider only: ownership of the entire range must already exist.
 * This creates metadata, not storage, a mapping, a device pin or VRAM ownership.
 * Current callers supply ordinary PMM RAM in actual CPU tests only. */
bool scanout_memory_backing_init_owned(ScanoutMemoryBacking*,u64 physical_base,u64 bytes,bool uncached);
/* Metadata only; the provider may release storage AFTER success. Requires an
 * owned live backing with no CPU or device pins. Imported/quarantined backing
 * never releases. Failed release preserves metadata and every outstanding pin. */
bool scanout_memory_backing_release(ScanoutMemoryBacking*);
bool scanout_memory_backing_valid(const ScanoutMemoryBacking*);
bool scanout_memory_backing_allows(const ScanoutMemoryBacking*,u64 physical_base,u64 bytes,bool uncached);
bool scanout_memory_cpu_acquire(ScanoutMemoryBacking*,u64 physical_base,u64 bytes,
    bool uncached,u64 owner,ScanoutMemoryCpuLease*);
bool scanout_memory_cpu_valid(const ScanoutMemoryCpuLease*,u64 owner);
/* Call only after every associated CPU alias has actually been removed.
 * Failure preserves the complete lease; it never certifies device completion. */
bool scanout_memory_cpu_release(ScanoutMemoryCpuLease*,u64 owner);
/* Permanently quarantines backing and blocks release/new aliases; CPU leases
 * may drain. This operation is not ordinary owned-backing retirement. */
bool scanout_memory_backing_close(ScanoutMemoryBacking*);
#endif
