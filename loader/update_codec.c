#include "update_codec.h"

static u32 rotate(u32 value, u32 bits) {
    return (value >> bits) | (value << (32U - bits));
}

u32 jup_get32(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

u64 jup_get64(const u8 *p) {
    return jup_get32(p) | (u64)jup_get32(p + 4) << 32;
}

void jup_put32(u8 *p, u32 value) {
    for (u32 i = 0; i < 4; ++i) p[i] = (u8)(value >> (i * 8));
}

void jup_put64(u8 *p, u64 value) {
    jup_put32(p, (u32)value);
    jup_put32(p + 4, (u32)(value >> 32));
}

int jup_equal(const void *a, const void *b, u32 size) {
    const u8 *x = a;
    const u8 *y = b;
    for (u32 i = 0; i < size; ++i) if (x[i] != y[i]) return 0;
    return 1;
}

u32 jup_crc32(const void *data, u32 size) {
    const u8 *p = data;
    u32 crc = ~0U;
    for (u32 i = 0; i < size; ++i) {
        crc ^= p[i];
        for (u32 bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

static void sha_block(JupSha256 *ctx) {
    static const u32 k[64] = {
        0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
        0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
        0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
        0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
        0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
        0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
        0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
        0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2
    };
    u32 w[64];
    for (u32 i = 0; i < 16; ++i) {
        const u8 *p = ctx->block + i * 4;
        w[i] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
    }
    for (u32 i = 16; i < 64; ++i) {
        u32 a = w[i - 15];
        u32 b = w[i - 2];
        w[i] = w[i - 16] + (rotate(a, 7) ^ rotate(a, 18) ^ (a >> 3)) + w[i - 7] +
               (rotate(b, 17) ^ rotate(b, 19) ^ (b >> 10));
    }
    u32 a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    u32 e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (u32 i = 0; i < 64; ++i) {
        u32 t = h + (rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
        u32 s = (rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t;
        d = c;
        c = b;
        b = a;
        a = t + s;
    }
    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

void jup_sha_init(JupSha256 *ctx) {
    static const u32 initial[8] = {
        0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19
    };
    for (u32 i = 0; i < 8; ++i) ctx->state[i] = initial[i];
    ctx->size = 0;
}

void jup_sha_add(JupSha256 *ctx, const void *data, u32 size) {
    const u8 *p = data;
    for (u32 i = 0; i < size; ++i) {
        ctx->block[ctx->size++ & 63U] = p[i];
        if (!(ctx->size & 63U)) sha_block(ctx);
    }
}

void jup_sha_end(JupSha256 *ctx, u8 hash[32]) {
    u64 bits = ctx->size * 8;
    u8 byte = 0x80;
    jup_sha_add(ctx, &byte, 1);
    byte = 0;
    while ((ctx->size & 63U) != 56) jup_sha_add(ctx, &byte, 1);
    for (u32 i = 0; i < 8; ++i) {
        byte = (u8)(bits >> (56 - i * 8));
        jup_sha_add(ctx, &byte, 1);
    }
    for (u32 i = 0; i < 32; ++i) hash[i] = (u8)(ctx->state[i / 4] >> (24 - (i & 3U) * 8));
}

void jup_hash(const void *data, u32 size, u8 hash[32]) {
    JupSha256 ctx;
    jup_sha_init(&ctx);
    jup_sha_add(&ctx, data, size);
    jup_sha_end(&ctx, hash);
}

int jup_bundle(const u8 *data, u32 size, u32 *kernel_size, u32 *rootfs_size) {
    if (size < 16 || size > JUP_BUILD_LIMIT || !jup_equal(data, "JCOSBLD1", 8)) return 0;
    u32 kernel = jup_get32(data + 8);
    u32 rootfs = jup_get32(data + 12);
    if (kernel < 64 || !rootfs || kernel > size - 16 || rootfs != size - 16 - kernel) return 0;
    if (!jup_equal(data + 16, "\177ELF\2\1", 6)) return 0;
    *kernel_size = kernel;
    *rootfs_size = rootfs;
    return 1;
}

/* LZ4 block format, including overlapping matches. No allocation or unchecked
 * pointer arithmetic. The encoder keeps the standard final-literal constraints. */
static int lz4(const u8 *src, u32 size, u8 *dst, u32 capacity) {
    u32 in = 0, out = 0;
    while (in < size) {
        u8 token = src[in++];
        u32 count = token >> 4;
        if (count == 15) {
            u8 extra;
            do {
                if (in == size) return 0;
                extra = src[in++];
                count += extra;
                if (count > capacity) return 0;
            } while (extra == 255);
        }
        if (count > size - in || count > capacity - out) return 0;
        for (u32 i = 0; i < count; ++i) dst[out++] = src[in++];
        if (in == size) return out == capacity;
        if (size - in < 2) return 0;
        u32 distance = src[in] | (u32)src[in + 1] << 8;
        in += 2;
        if (!distance || distance > out) return 0;
        count = (token & 15U) + 4;
        if ((token & 15U) == 15) {
            u8 extra;
            do {
                if (in == size) return 0;
                extra = src[in++];
                count += extra;
                if (count > capacity) return 0;
            } while (extra == 255);
        }
        if (count > capacity - out) return 0;
        for (u32 i = 0; i < count; ++i) {
            dst[out] = dst[out - distance];
            ++out;
        }
    }
    return out == capacity;
}

int jup_apply(const u8 *base, u32 base_size, const u8 *patch, u32 patch_size,
              u32 blocks, u8 *target, u32 target_size, u8 *scratch) {
    if (!target_size || target_size > JUP_BUILD_LIMIT || base_size > JUP_BUILD_LIMIT ||
        patch_size > JUP_PATCH_LIMIT || blocks != (target_size + JUP_BLOCK_SIZE - 1) / JUP_BLOCK_SIZE) return 0;
    u32 in = 0, out = 0;
    for (u32 block = 0; block < blocks; ++block) {
        if (patch_size - in < 8) return 0;
        u32 packed = jup_get32(patch + in);
        u32 raw = jup_get32(patch + in + 4);
        in += 8;
        if (!raw || raw > JUP_SCRATCH_SIZE || !packed || packed > raw || packed > patch_size - in) return 0;
        if (packed == raw) {
            for (u32 i = 0; i < raw; ++i) scratch[i] = patch[in + i];
        } else if (!lz4(patch + in, packed, scratch, raw)) {
            return 0;
        }
        in += packed;
        u32 pos = 0;
        u32 end = target_size - out > JUP_BLOCK_SIZE ? out + JUP_BLOCK_SIZE : target_size;
        while (pos < raw) {
            u8 op = scratch[pos++];
            if (raw - pos < (op == 1 ? 4U : 8U) || op > 2) return 0;
            u32 offset = 0;
            if (op != 1) {
                offset = jup_get32(scratch + pos);
                pos += 4;
            }
            u32 count = jup_get32(scratch + pos);
            pos += 4;
            if (!count || count > end - out) return 0;
            if (op != 1 && (offset > base_size || count > base_size - offset)) return 0;
            if (op != 0 && count > raw - pos) return 0;
            for (u32 i = 0; i < count; ++i) {
                u8 value = op == 0 ? base[offset + i] : scratch[pos + i];
                if (op == 2) value = (u8)(value + base[offset + i]);
                target[out++] = value;
            }
            if (op != 0) pos += count;
        }
        if (out != end) return 0;
    }
    return in == patch_size && out == target_size;
}
