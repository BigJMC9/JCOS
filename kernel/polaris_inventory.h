#ifndef JAOS_POLARIS_INVENTORY_H
#define JAOS_POLARIS_INVENTORY_H
#include "polaris_memory_plan.h"

/* One ordered diagnostic window: six CRTC controls, two shared samples, six
 * controls. Samples are observations, never an atomic hardware snapshot. */
#define POLARIS_INVENTORY_SAMPLE (4U+POLARIS_VM_FIELDS+POLARIS_ENGINE_FIELDS+2U+6U*POLARIS_SURFACE_FIELDS)
#define POLARIS_INVENTORY_LOADS (12U+2U*POLARIS_INVENTORY_SAMPLE)
typedef enum {
    POLARIS_INVENTORY_CRTC, POLARIS_INVENTORY_MEMORY, POLARIS_INVENTORY_VM,
    POLARIS_INVENTORY_ENGINE, POLARIS_INVENTORY_RESERVATION, POLARIS_INVENTORY_SURFACE
} PolarisInventoryKind;
typedef struct {PolarisInventoryKind kind;u32 unit,field;} PolarisInventoryRead;
typedef struct {
    void *context;
    bool (*admit)(void*);
    bool (*read)(void*,const PolarisInventoryRead*,u32*);
} PolarisInventoryIo;
/* Pure semantic schedule: no addresses or register access. Invalid indices
 * clear a disjoint output. */
bool polaris_inventory_select(u32 index,PolarisInventoryRead*);
/* IEEE CRC32 over exactly342 explicit LE words; transfer damage detection,
 * not authentication, provenance or an ownership witness. NULL returns zero. */
u32 polaris_inventory_crc(const u32 values[POLARIS_INVENTORY_LOADS]);
/* Exact kernel buffers must be disjoint from boot/bar/io/attempt count.
 * One callback per admitted selector; no retries. Disjoint output is cleared
 * on failure. Attempt count includes a callback that refuses its load. */
bool polaris_inventory_collect(const BootInfo*,const BootDisplayBar*,const PolarisInventoryIo*,
    u32 values[POLARIS_INVENTORY_LOADS],u32 *attempts);
/* Reuses the existing decoders and conservative planner. Shared brackets do
 * not clear its authority blockers or prove stability between samples. */
bool polaris_inventory_decode(const BootInfo*,const BootDisplayBar*,const u32*,
    const u64 rom[POLARIS_ROM_MEMORY_WORDS],u32 rom_bytes,PolarisMemoryPlan*);

#define POLARIS_INVENTORY_CHUNK_WORDS 16U
#define POLARIS_INVENTORY_CHUNKS ((POLARIS_INVENTORY_LOADS+15U)/16U)
/* Kernel diagnostic RAM only. Zeroed storage stays at its original address;
 * publish once, after complete capture, verified cleanup and successful decode.
 * UP monitor serializes publication/queries. No access or ownership grant. */
typedef struct PolarisInventoryRecord {
    const struct PolarisInventoryRecord *self;
    u32 words[POLARIS_INVENTORY_LOADS],crc;
    bool published;
} PolarisInventoryRecord;
typedef struct {u32 words,chunks,crc;} PolarisInventoryRecordInfo;
typedef struct {
    u32 index,count,record_crc,crc;
    u32 words[POLARIS_INVENTORY_CHUNK_WORDS];
} PolarisInventoryRecordChunk;
bool polaris_inventory_record_publish(PolarisInventoryRecord*,const u32*,u32 count);
bool polaris_inventory_record_info(const PolarisInventoryRecord*,PolarisInventoryRecordInfo*);
bool polaris_inventory_record_chunk(const PolarisInventoryRecord*,u32 index,PolarisInventoryRecordChunk*);
/* Strict decimal 0..21; no leading zeroes, signs, spaces or overflow. */
bool polaris_inventory_record_index(const char*,u32*);
void polaris_inventory_capture(const BootInfo*);
/* Queries immutable validated RAM only; cannot reset the one-attempt guard. */
void polaris_inventory_data(const char *args);
#endif
