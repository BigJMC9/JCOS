#ifndef JCOS_AMD_POLARIS_PROGRAM_H
#define JCOS_AMD_POLARIS_PROGRAM_H
#include "../../include/polaris_rebind_protocol.h"
typedef struct {
    void *context;
    int (*exchange)(void *,JcosU32 operation,JcosU32 field,JcosU32 payload,JcosU32 *value);
} PolarisUserProgramIo;
/* Driver-side vendor sequence; the kernel independently constrains every IO. */
int polaris_user_program(const PolarisUserProgramIo *io,JcosU32 flip,JcosU32 *frame_delta);
/* Expected target comes from immutable startup configuration. This describes
 * the same-buffer address sequence, never a caller-selected register grant. */
int polaris_user_program_target(const PolarisUserProgramIo*,JcosU64 gpu_address,JcosU32 flip,JcosU32 *frame_delta);
/* Staged transition: validate the current address before writing the immutable
 * destination. Readback/frame progress does not prove old storage may be freed. */
int polaris_user_program_switch(const PolarisUserProgramIo*,JcosU64 current_gpu_address,
    JcosU64 destination_gpu_address,JcosU32 flip,JcosU32 *frame_delta);
#endif
