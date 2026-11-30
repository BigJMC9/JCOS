#ifndef JCOS_UPDATE_CODEC_H
#define JCOS_UPDATE_CODEC_H

#include "../include/boot_info.h"

#define JUP_BLOCK_SIZE 65536U
#define JUP_SCRATCH_SIZE 131072U
#define JUP_HEADER_SIZE 120U
#define JUP_SLOT_SIZE 96U
#define JUP_PACKET_SIZE 1024U
/* The wire format uses u32 lengths. Leave room to round a build up to a
 * complete decoder block and to include the package header without overflow.
 * Actual buffers are allocated to their real sizes, not these maxima. */
#define JUP_BUILD_LIMIT (0xFFFFFFFFU - (JUP_BLOCK_SIZE - 1U))
#define JUP_PATCH_LIMIT (0xFFFFFFFFU - JUP_HEADER_SIZE)

_Static_assert(JUP_BUILD_LIMIT + (JUP_BLOCK_SIZE - 1U) == 0xFFFFFFFFU, "update block rounding limit");
_Static_assert(JUP_PATCH_LIMIT + JUP_HEADER_SIZE == 0xFFFFFFFFU, "update package length limit");

typedef struct {
    u32 state[8];
    u64 size;
    u8 block[64];
} JupSha256;

void jup_sha_init(JupSha256 *ctx);
void jup_sha_add(JupSha256 *ctx, const void *data, u32 size);
void jup_sha_end(JupSha256 *ctx, u8 hash[32]);
void jup_hash(const void *data, u32 size, u8 hash[32]);
u32 jup_crc32(const void *data, u32 size);
u32 jup_get32(const u8 *p);
u64 jup_get64(const u8 *p);
void jup_put32(u8 *p, u32 value);
void jup_put64(u8 *p, u64 value);
int jup_equal(const void *a, const void *b, u32 size);
int jup_bundle(const u8 *data, u32 size, u32 *kernel_size, u32 *rootfs_size);
/* Scratch is JUP_SCRATCH_SIZE bytes. All lengths and references are checked. */
int jup_apply(const u8 *base, u32 base_size, const u8 *patch, u32 patch_size,
              u32 blocks, u8 *target, u32 target_size, u8 *scratch);

#endif
