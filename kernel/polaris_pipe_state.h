#ifndef JAOS_POLARIS_PIPE_STATE_H
#define JAOS_POLARIS_PIPE_STATE_H
#include "types.h"
#include "../include/boot_info.h"
/* Diagnostic only: power triples first, then display controls, twice.
 * No PGFSM encoding is treated as proof of a powered/accessible domain. */
typedef enum {
 POLARIS_PIPE_PG_CONFIG,POLARIS_PIPE_PG_ENABLE,POLARIS_PIPE_PG_STATUS,
 POLARIS_PIPE_CRTC,POLARIS_PIPE_GRPH_ENABLE,POLARIS_PIPE_CURSOR,POLARIS_PIPE_UPDATE,
 POLARIS_PIPE_STATE_FIELDS
} PolarisPipeStateField;
#define POLARIS_PIPE_STATE_SAMPLE 42U
#define POLARIS_PIPE_STATE_LOADS 84U
typedef struct {void *context;bool (*admit)(void*);bool (*read)(void*,u32,PolarisPipeStateField,u32*);} PolarisPipeStateIo;
typedef struct {
 u32 raw[2][6][POLARIS_PIPE_STATE_FIELDS];
 u32 changed_power_mask,changed_display_mask;
 u32 update_busy_mask[2],update_unknown_mask[2],stopped_enabled_mask[2],reserved_power_mask[2];
} PolarisPipeStateObservation;
bool polaris_pipe_state_select(u32 index,u32 *pipe,PolarisPipeStateField *field);
bool polaris_pipe_state_offset(u32 pipe,PolarisPipeStateField field,u64 bar_bytes,u32*);
bool polaris_pipe_state_collect(const PolarisPipeStateIo*,u32*,u32 *attempts);
bool polaris_pipe_state_decode(const u32*,PolarisPipeStateObservation*);
u32 polaris_pipe_state_crc(const u32*);
typedef struct PolarisPipeStateRecord {
 const struct PolarisPipeStateRecord *self;
 u32 words[POLARIS_PIPE_STATE_LOADS],crc;
 bool published;
} PolarisPipeStateRecord;
/* Fixed-address,zeroed,once-published kernel RAM. No GPU access in queries. */
bool polaris_pipe_state_record_publish(PolarisPipeStateRecord*,const u32*);
bool polaris_pipe_state_record_copy(const PolarisPipeStateRecord*,u32*,u32 *crc);
void polaris_pipe_state_capture(const BootInfo*);
void polaris_pipe_state_data(const char *args);
#endif
