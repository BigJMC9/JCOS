#include <stdio.h>
#include <stdlib.h>
#include "../../loader/update_codec.h"

static u8 *read_all(const char *path, u32 *size) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    fseek(file, 0, SEEK_END);
    long count = ftell(file);
    rewind(file);
    if (count < 0 || (unsigned long)count > JUP_PATCH_LIMIT + JUP_HEADER_SIZE) exit(2);
    *size = (u32)count;
    u8 *data = malloc(*size ? *size : 1);
    if (!data || fread(data, 1, *size, file) != *size) exit(2);
    fclose(file);
    return data;
}

int main(int argc, char **argv) {
    if (argc == 2) {
        printf("%u %u %u\n", JUP_BUILD_LIMIT, JUP_PATCH_LIMIT,
               (JUP_BUILD_LIMIT + JUP_BLOCK_SIZE - 1) / JUP_BLOCK_SIZE);
        return 0;
    }
    if (argc == 3) {
        u32 size;
        u8 hash[32];
        u8 *data = read_all(argv[1], &size);
        if (!data) return 2;
        jup_hash(data, size, hash);
        printf("%08x ", jup_crc32(data, size));
        for (u32 i = 0; i < 32; ++i) printf("%02x", hash[i]);
        putchar('\n');
        free(data);
        return 0;
    }
    if (argc != 4) return 2;
    u32 base_size, patch_size;
    u8 *base = read_all(argv[1], &base_size);
    u8 *patch = read_all(argv[2], &patch_size);
    if (!base || !patch || patch_size < JUP_HEADER_SIZE) return 2;
    u32 target_size = jup_get32(patch + 12);
    if (target_size > JUP_BUILD_LIMIT) return 1;
    u8 *target = malloc(target_size ? target_size : 1);
    u8 *scratch = malloc(JUP_SCRATCH_SIZE);
    int result = jup_apply(base, base_size, patch + JUP_HEADER_SIZE, patch_size - JUP_HEADER_SIZE,
                           jup_get32(patch + 16), target, target_size, scratch);
    if (result) {
        FILE *out = fopen(argv[3], "wb");
        if (!out || fwrite(target, 1, target_size, out) != target_size) return 2;
        fclose(out);
    }
    free(target);
    free(scratch);
    free(base);
    free(patch);
    return result ? 0 : 1;
}
