#ifndef JAOS_POLARIS_SURFACE_RECORD_H
#define JAOS_POLARIS_SURFACE_RECORD_H
#include "polaris_surfaces.h"

#define POLARIS_SURFACE_RECORD_CHUNK_WORDS 16U
#define POLARIS_SURFACE_RECORD_CHUNKS ((POLARIS_SURFACE_LOADS+15U)/16U)

/* Retained diagnostic data only: no IO, allocation, pointer export or access
 * grant. Caller supplies a validated capture AFTER verified MMIO cleanup.
 * Storage starts zeroed, stays at its original address and publishes once.
 * Callers serialize publication/queries under the current UP monitor profile. */
typedef struct PolarisSurfaceRecord {
    const struct PolarisSurfaceRecord *self;
    u32 words[POLARIS_SURFACE_LOADS];
    u32 crc;
    bool published;
} PolarisSurfaceRecord;
typedef struct {u32 words,chunks,crc;} PolarisSurfaceRecordInfo;
typedef struct {
    u32 index,count,record_crc,crc;
    u32 words[POLARIS_SURFACE_RECORD_CHUNK_WORDS];
} PolarisSurfaceRecordChunk;

bool polaris_surface_record_publish(PolarisSurfaceRecord*,const u32*,u32 count);
bool polaris_surface_record_info(const PolarisSurfaceRecord*,PolarisSurfaceRecordInfo*);
bool polaris_surface_record_chunk(const PolarisSurfaceRecord*,u32 index,PolarisSurfaceRecordChunk*);
/* Strict decimal index; no leading zeroes, signs, whitespace or overflow. */
bool polaris_surface_record_index(const char*,u32*);
#endif
