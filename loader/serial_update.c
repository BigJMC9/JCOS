#include "serial_update.h"
#include "update_codec.h"

/* Fixed legacy COM1 is intentional: firmware Serial I/O instances need not map
 * to the motherboard COM1. Firmware still owns all filesystem operations. */
#define COM1 0x3F8U
#define HELLO 0U
#define START 1U
#define DATA 2U
#define FINISH 3U
#define BOOT 4U
#define ROLLBACK 5U
#define ACK 0x80U
#define NAK 0x81U
#define ERROR 0x82U

static EFI_GUID loaded_guid = {0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static EFI_GUID fs_guid = {0x964E5B22, 0x6459, 0x11D2, {0x8E, 0x39, 0, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static EFI_GUID info_guid = {0x09576E92, 0x6D3F, 0x11D2, {0x8E, 0x39, 0, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static CHAR16 kernel_a[] = {'\\', 'K', 'E', 'R', 'N', 'E', 'L', '.', 'E', 'L', 'F', 0};
static CHAR16 rootfs_a[] = {'\\', 'R', 'O', 'O', 'T', 'F', 'S', '.', 'T', 'A', 'R', 0};
static CHAR16 kernel_b[] = {'\\', 'K', 'E', 'R', 'N', '-', 'B', '.', 'E', 'L', 'F', 0};
static CHAR16 rootfs_b[] = {'\\', 'R', 'O', 'O', 'T', '-', 'B', '.', 'T', 'A', 'R', 0};
static CHAR16 slot_a[] = {'\\', 'S', 'L', 'O', 'T', '-', 'A', '.', 'D', 'A', 'T', 0};
static CHAR16 slot_b[] = {'\\', 'S', 'L', 'O', 'T', '-', 'B', '.', 'D', 'A', 'T', 0};
static CHAR16 *kernels[] = {kernel_a, kernel_b};
static CHAR16 *archives[] = {rootfs_a, rootfs_b};
static CHAR16 *slots[] = {slot_a, slot_b};
static u8 io_buffer[32768];
static u8 packet[12 + JUP_PACKET_SIZE + 4];
static u8 reply[12 + JUP_PACKET_SIZE + 4];

typedef struct {
    EFI_BOOT_SERVICES *bs;
    EFI_FILE_PROTOCOL *root;
    u8 records[2][JUP_SLOT_SIZE];
    int valid[2];
    int active;
    int legacy;
} Update;

#ifdef JCOS_UPDATE_TEST
extern u8 jup_test_in8(u16 port);
extern void jup_test_out8(u16 port, u8 value);
#define port_in jup_test_in8
#define port_out jup_test_out8
#else
static u8 port_in(u16 port) {
    u8 value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void port_out(u16 port, u8 value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}
#endif

static int uart_init(void) {
    u8 saved = port_in(COM1 + 7);
    port_out(COM1 + 7, 0x5A);
    if (port_in(COM1 + 7) != 0x5A) return 0;
    port_out(COM1 + 7, saved);
    port_out(COM1 + 1, 0);
    port_out(COM1 + 3, 0x80);
    port_out(COM1, 1); /* 115200 baud */
    port_out(COM1 + 1, 0);
    port_out(COM1 + 3, 3); /* 8N1 */
    port_out(COM1 + 2, 0x07); /* FIFO enabled, clear both queues */
    port_out(COM1 + 4, 3); /* DTR/RTS, no hardware flow control */
    return 1;
}

static int read_byte(Update *u, u8 *byte, u32 *budget) {
    while (*budget) {
        u8 status = port_in(COM1 + 5);
        if (status & 1U) {
            *byte = port_in(COM1);
            --*budget;
            /* Discard a byte with framing, parity or overrun errors. CRC and
             * the sender's timeout recover the whole damaged packet. */
            if (!(status & 0x1EU)) return 1;
        } else {
            u32 delay = *budget < 100 ? *budget : 100;
            u->bs->Stall(delay);
            *budget -= delay;
        }
    }
    return 0;
}

static void send_reply(Update *u, u32 sequence, u16 type, const u8 *data, u32 size) {
    for (u32 i = 0; i < 4; ++i) reply[i] = (u8)"JUP1"[i];
    jup_put32(reply + 4, sequence);
    reply[8] = (u8)type;
    reply[9] = (u8)(type >> 8);
    reply[10] = (u8)size;
    reply[11] = (u8)(size >> 8);
    for (u32 i = 0; i < size; ++i) reply[12 + i] = data[i];
    jup_put32(reply + 12 + size, jup_crc32(reply, 12 + size));
    for (u32 i = 0; i < size + 16; ++i) {
        u32 budget = 10000;
        while (!(port_in(COM1 + 5) & 0x20U) && budget) {
            u->bs->Stall(100);
            --budget;
        }
        if (!budget) return;
        port_out(COM1, reply[i]);
    }
}

/* A finite budget includes both idle polls and received bytes, so line noise
 * cannot indefinitely extend the normal boot window. */
static int receive_locked(Update *u, u32 *budget, u32 *sequence, u16 *type, u32 *size, u32 *fingerprint) {
    u32 magic = 0;
    u8 byte;
    while (read_byte(u, &byte, budget)) {
        magic = (magic >> 8) | (u32)byte << 24;
        if (magic == 0x3150554AU) break;
    }
    if (magic != 0x3150554AU) return 0;
    for (u32 i = 0; i < 4; ++i) packet[i] = (u8)"JUP1"[i];
    for (u32 i = 4; i < 12; ++i) if (!read_byte(u, packet + i, budget)) return 0;
    *sequence = jup_get32(packet + 4);
    *type = packet[8] | (u16)packet[9] << 8;
    *size = packet[10] | (u32)packet[11] << 8;
    if (*size > JUP_PACKET_SIZE) return -1;
    for (u32 i = 12; i < 16 + *size; ++i) if (!read_byte(u, packet + i, budget)) return 0;
    *fingerprint = jup_get32(packet + 12 + *size);
    return *fingerprint == jup_crc32(packet, 12 + *size) ? 1 : -1;
}

static int receive_budget(Update *u, u32 *budget, u32 *sequence, u16 *type, u32 *size, u32 *fingerprint) {
    /* Firmware terminal timer callbacks can consume COM1 as console input.
     * Exclude those callbacks while receiving a frame. Stall is permitted at
     * TPL_NOTIFY; restore TPL before any allocation or filesystem operation. */
    UINTN previous = u->bs->RaiseTPL(16);
    int result = receive_locked(u, budget, sequence, type, size, fingerprint);
    u->bs->RestoreTPL(previous);
    return result;
}

static int receive(Update *u, u32 budget, u32 *sequence, u16 *type, u32 *size, u32 *fingerprint) {
    return receive_budget(u, &budget, sequence, type, size, fingerprint);
}

static EFI_STATUS file_size(Update *u, EFI_FILE_PROTOCOL *file, u32 *size) {
    UINTN needed = 0;
    EFI_STATUS status = file->GetInfo(file, &info_guid, &needed, 0);
    if (status != EFI_BUFFER_TOO_SMALL || needed < sizeof(EFI_FILE_INFO_PREFIX)) return EFI_DEVICE_ERROR;
    void *info = 0;
    status = u->bs->AllocatePool(EfiLoaderData, needed, &info);
    if (EFI_ERROR(status)) return status;
    status = file->GetInfo(file, &info_guid, &needed, info);
    if (!EFI_ERROR(status)) {
        u64 length = ((EFI_FILE_INFO_PREFIX *)info)->FileSize;
        if (length > JUP_BUILD_LIMIT) status = EFI_UNSUPPORTED;
        else *size = (u32)length;
    }
    u->bs->FreePool(info);
    return status;
}

static EFI_STATUS read_file(Update *u, CHAR16 *path, u8 *data, u32 capacity, u32 *size) {
    EFI_FILE_PROTOCOL *file = 0;
    EFI_STATUS status = u->root->Open(u->root, &file, path, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(status)) return status;
    status = file_size(u, file, size);
    if (!EFI_ERROR(status) && *size > capacity) status = EFI_BUFFER_TOO_SMALL;
    if (!EFI_ERROR(status) && data) {
        UINTN count = *size;
        status = file->Read(file, &count, data);
        if (!EFI_ERROR(status) && count != *size) status = EFI_DEVICE_ERROR;
    }
    file->Close(file);
    return status;
}

static EFI_STATUS hash_file(Update *u, CHAR16 *path, u32 expected_size, u8 hash[32]) {
    EFI_FILE_PROTOCOL *file = 0;
    EFI_STATUS status = u->root->Open(u->root, &file, path, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(status)) return status;
    u32 size = 0;
    status = file_size(u, file, &size);
    if (!EFI_ERROR(status) && size != expected_size) status = EFI_LOAD_ERROR;
    JupSha256 ctx;
    jup_sha_init(&ctx);
    for (u32 offset = 0; !EFI_ERROR(status) && offset < size;) {
        UINTN count = size - offset < sizeof(io_buffer) ? size - offset : sizeof(io_buffer);
        UINTN requested = count;
        status = file->Read(file, &count, io_buffer);
        if (!EFI_ERROR(status) && count != requested) status = EFI_DEVICE_ERROR;
        if (EFI_ERROR(status)) break;
        jup_sha_add(&ctx, io_buffer, (u32)count);
        offset += (u32)count;
    }
    if (!EFI_ERROR(status)) jup_sha_end(&ctx, hash);
    file->Close(file);
    return status;
}

static int valid_record(const u8 *record) {
    u32 kernel = jup_get32(record + 16);
    u32 rootfs = jup_get32(record + 20);
    return jup_equal(record, "JCOSSLO1", 8) && jup_get64(record + 8) && kernel >= 64 && rootfs &&
           kernel <= JUP_BUILD_LIMIT - 16 && rootfs <= JUP_BUILD_LIMIT - 16 - kernel &&
           jup_get32(record + 88) == 0 && jup_get32(record + 92) == jup_crc32(record, 92);
}

static int verify_slot(Update *u, int slot, const u8 *record) {
    u8 hash[32];
    if (!valid_record(record)) return 0;
    if (EFI_ERROR(hash_file(u, kernels[slot], jup_get32(record + 16), hash)) ||
        !jup_equal(hash, record + 24, 32)) return 0;
    return !EFI_ERROR(hash_file(u, archives[slot], jup_get32(record + 20), hash)) &&
           jup_equal(hash, record + 56, 32);
}

/* Replace only inactive data files. Deleting before CREATE avoids stale tails
 * when a new artifact shrinks. A successful Flush and Close are mandatory. */
static EFI_STATUS write_file(Update *u, CHAR16 *path, const u8 *data, u32 size, int replace) {
    EFI_FILE_PROTOCOL *file = 0;
    u64 mode = EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE;
    EFI_STATUS status = u->root->Open(u->root, &file, path, mode, 0);
    if (!EFI_ERROR(status) && replace) {
        status = file->Delete(file); /* Delete closes the handle, including on failure. */
        file = 0;
        if (status != EFI_SUCCESS) return EFI_DEVICE_ERROR;
    } else if (EFI_ERROR(status) && status != EFI_NOT_FOUND) {
        return status;
    }
    if (!file) status = u->root->Open(u->root, &file, path, mode | EFI_FILE_MODE_CREATE, 0);
    if (EFI_ERROR(status)) return status;
    status = file->SetPosition(file, 0);
    for (u32 offset = 0; !EFI_ERROR(status) && offset < size;) {
        UINTN count = size - offset < sizeof(io_buffer) ? size - offset : sizeof(io_buffer);
        UINTN requested = count;
        status = file->Write(file, &count, (void *)(data + offset));
        if (!EFI_ERROR(status) && count != requested) status = EFI_DEVICE_ERROR;
        if (EFI_ERROR(status)) break;
        offset += (u32)count;
    }
    if (!EFI_ERROR(status)) status = file->Flush(file);
    EFI_STATUS close_status = file->Close(file);
    return EFI_ERROR(status) ? status : close_status;
}

static void record_crc(u8 *record) {
    jup_put32(record + 92, jup_crc32(record, 92));
}

static EFI_STATUS load_base(Update *u, u8 **base, u32 *size) {
    const u8 *record = u->records[u->active];
    u32 kernel = jup_get32(record + 16);
    u32 rootfs = jup_get32(record + 20);
    *size = 16 + kernel + rootfs;
    EFI_STATUS status = u->bs->AllocatePool(EfiLoaderData, *size, (void **)base);
    if (EFI_ERROR(status)) return status;
    for (u32 i = 0; i < 8; ++i) (*base)[i] = (u8)"JCOSBLD1"[i];
    jup_put32(*base + 8, kernel);
    jup_put32(*base + 12, rootfs);
    u32 actual = 0;
    status = read_file(u, kernels[u->active], *base + 16, kernel, &actual);
    if (!EFI_ERROR(status) && actual != kernel) status = EFI_LOAD_ERROR;
    if (!EFI_ERROR(status)) status = read_file(u, archives[u->active], *base + 16 + kernel, rootfs, &actual);
    if (!EFI_ERROR(status) && actual != rootfs) status = EFI_LOAD_ERROR;
    return status;
}

static EFI_STATUS install(Update *u, const u8 *target, u32 size) {
    u32 kernel = 0, rootfs = 0;
    if (!jup_bundle(target, size, &kernel, &rootfs)) return EFI_LOAD_ERROR;
    int inactive = 1 - u->active;
    u64 generation = jup_get64(u->records[u->active] + 8);
    if (generation == ~0ULL) return EFI_UNSUPPORTED;
    if (u->legacy) {
        EFI_STATUS status = write_file(u, slots[u->active], u->records[u->active], JUP_SLOT_SIZE, 0);
        if (EFI_ERROR(status)) return status;
        u->legacy = 0;
    }
    u8 record[JUP_SLOT_SIZE] = {0};
    /* Persist invalidation before changing any file referenced by that slot. */
    EFI_STATUS status = write_file(u, slots[inactive], record, sizeof(record), 1);
    if (EFI_ERROR(status)) return status;
    u->valid[inactive] = 0;
    status = write_file(u, kernels[inactive], target + 16, kernel, 1);
    if (EFI_ERROR(status)) return status;
    status = write_file(u, archives[inactive], target + 16 + kernel, rootfs, 1);
    if (EFI_ERROR(status)) return status;
    for (u32 i = 0; i < 8; ++i) record[i] = (u8)"JCOSSLO1"[i];
    jup_put64(record + 8, generation + 1);
    jup_put32(record + 16, kernel);
    jup_put32(record + 20, rootfs);
    jup_hash(target + 16, kernel, record + 24);
    jup_hash(target + 16 + kernel, rootfs, record + 56);
    record_crc(record);
    /* Read-back hashes cover the files actually on the filesystem. */
    if (!verify_slot(u, inactive, record)) return EFI_DEVICE_ERROR;
    status = write_file(u, slots[inactive], record, sizeof(record), 0);
    if (EFI_ERROR(status)) return status;
    u32 actual = 0;
    status = read_file(u, slots[inactive], u->records[inactive], JUP_SLOT_SIZE, &actual);
    if (EFI_ERROR(status) || actual != JUP_SLOT_SIZE || !jup_equal(record, u->records[inactive], JUP_SLOT_SIZE))
        return EFI_DEVICE_ERROR;
    u->valid[inactive] = 1;
    u->active = inactive;
    return EFI_SUCCESS;
}

static EFI_STATUS rollback(Update *u) {
    int previous = 1 - u->active;
    u64 generation = jup_get64(u->records[u->active] + 8);
    if (!u->valid[previous] || generation == ~0ULL || !verify_slot(u, previous, u->records[previous]))
        return EFI_NOT_FOUND;
    u8 record[JUP_SLOT_SIZE];
    for (u32 i = 0; i < JUP_SLOT_SIZE; ++i) record[i] = u->records[previous][i];
    jup_put64(record + 8, generation + 1);
    record_crc(record);
    EFI_STATUS status = write_file(u, slots[previous], record, sizeof(record), 0);
    if (EFI_ERROR(status)) return status;
    u32 actual = 0;
    status = read_file(u, slots[previous], u->records[previous], JUP_SLOT_SIZE, &actual);
    if (EFI_ERROR(status) || actual != JUP_SLOT_SIZE || !jup_equal(record, u->records[previous], JUP_SLOT_SIZE))
        return EFI_DEVICE_ERROR;
    u->active = previous;
    return EFI_SUCCESS;
}

static void error_reply(Update *u, u32 sequence, const char *message) {
    u32 size = 0;
    while (message[size]) ++size;
    send_reply(u, sequence, ERROR, (const u8 *)message, size);
}

static void serve(Update *u) {
    u32 sequence = 0, size = 0, fingerprint = 0;
    u16 type = 0;
    u32 boot_budget = 3000000;
    int received = 0;
    while (boot_budget) {
        received = receive_budget(u, &boot_budget, &sequence, &type, &size, &fingerprint);
        if (received == 1 && type == HELLO && !sequence && !size) break;
    }
    if (received != 1 || type != HELLO || sequence || size) return;
    u8 *base = 0, *patch = 0, *target = 0, *scratch = 0;
    u32 base_size = 0, patch_size = 0, offset = 0;
    u8 header[JUP_HEADER_SIZE];
    u8 identity[36];
    EFI_STATUS status = load_base(u, &base, &base_size);
    if (EFI_ERROR(status)) {
        error_reply(u, 0, "cannot read installed build");
        goto done;
    }
    jup_put32(identity, base_size);
    jup_hash(base, base_size, identity + 4);
    send_reply(u, 0, ACK, identity, sizeof(identity));
    u32 expected = 1, last_fingerprint = fingerprint, idle = 0;
    int committed = 0;
    while (idle < 60) {
        /* A full frame takes at most 91 ms at 115200 baud. Expire partial
         * frames well before the host's two-second retransmission timeout,
         * so a retry cannot be mistaken for the tail of a truncated frame. */
        received = receive(u, 500000, &sequence, &type, &size, &fingerprint);
        if (!received) {
            ++idle;
            continue;
        }
        if (received < 0) {
            send_reply(u, sequence, NAK, 0, 0);
            continue;
        }
        idle = 0;
        if (sequence == expected - 1 && fingerprint == last_fingerprint) {
            send_reply(u, sequence, ACK, sequence ? 0 : identity, sequence ? 0 : sizeof(identity));
            continue;
        }
        if (sequence != expected) {
            send_reply(u, sequence, NAK, 0, 0);
            continue;
        }
        if (type == BOOT && !size) {
            send_reply(u, sequence, ACK, 0, 0);
            /* Keep the last ACK retryable before handing the UART to the OS. */
            for (u32 attempt = 0; attempt < 5; ++attempt) {
                u32 again = 0, count = 0, check = 0;
                u16 kind = 0;
                if (receive(u, 200000, &again, &kind, &count, &check) == 1 &&
                    again == sequence && kind == BOOT && !count) send_reply(u, again, ACK, 0, 0);
            }
            break;
        }
        if (type == ROLLBACK && expected == 1 && !size) {
            status = rollback(u);
            if (EFI_ERROR(status)) {
                error_reply(u, sequence, "no previous verified slot or rollback write failed");
                break;
            }
            committed = 1;
        } else if (type == START && expected == 1 && size == JUP_HEADER_SIZE) {
            for (u32 i = 0; i < size; ++i) header[i] = packet[12 + i];
            u32 target_size = jup_get32(header + 12);
            patch_size = jup_get32(header + 20);
            if (!jup_equal(header, "JCOSUPD1", 8) || jup_get32(header + 8) != base_size ||
                !jup_equal(header + 24, identity + 4, 32) || target_size < 16 || target_size > JUP_BUILD_LIMIT ||
                !patch_size || patch_size > JUP_PATCH_LIMIT ||
                jup_get32(header + 16) != (target_size + JUP_BLOCK_SIZE - 1) / JUP_BLOCK_SIZE) {
                error_reply(u, sequence, "base SHA-256 mismatch or invalid patch header");
                break;
            }
            status = u->bs->AllocatePool(EfiLoaderData, patch_size, (void **)&patch);
            if (EFI_ERROR(status)) {
                error_reply(u, sequence, "not enough RAM for patch");
                break;
            }
        } else if (type == DATA && patch && !committed && size && size <= patch_size - offset) {
            for (u32 i = 0; i < size; ++i) patch[offset + i] = packet[12 + i];
            offset += size;
        } else if (type == FINISH && patch && !committed && !size && offset == patch_size) {
            u8 hash[32];
            jup_hash(patch, patch_size, hash);
            if (!jup_equal(hash, header + 88, 32)) {
                error_reply(u, sequence, "patch SHA-256 mismatch");
                break;
            }
            u32 target_size = jup_get32(header + 12);
            status = u->bs->AllocatePool(EfiLoaderData, target_size, (void **)&target);
            if (!EFI_ERROR(status)) status = u->bs->AllocatePool(EfiLoaderData, JUP_SCRATCH_SIZE, (void **)&scratch);
            if (EFI_ERROR(status) || !jup_apply(base, base_size, patch, patch_size, jup_get32(header + 16),
                                              target, target_size, scratch)) {
                error_reply(u, sequence, "invalid binary delta or insufficient RAM");
                break;
            }
            jup_hash(target, target_size, hash);
            if (!jup_equal(hash, header + 56, 32)) {
                error_reply(u, sequence, "reconstructed build SHA-256 mismatch");
                break;
            }
            status = install(u, target, target_size);
            if (EFI_ERROR(status)) {
                error_reply(u, sequence, "inactive slot write/flush/read-back failed (check free space)");
                break;
            }
            committed = 1;
        } else {
            error_reply(u, sequence, "unexpected packet or patch length");
            break;
        }
        send_reply(u, sequence, ACK, 0, 0);
        last_fingerprint = fingerprint;
        ++expected;
    }
done:
    if (scratch) u->bs->FreePool(scratch);
    if (target) u->bs->FreePool(target);
    if (patch) u->bs->FreePool(patch);
    if (base) u->bs->FreePool(base);
}

EFI_STATUS jup_prepare(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, CHAR16 **kernel, CHAR16 **rootfs) {
    Update u = {0};
    u.bs = st->BootServices;
    /* Patching and hashing large archives can exceed the firmware watchdog. */
    u.bs->SetWatchdogTimer(0, 0, 0, 0);
    EFI_LOADED_IMAGE_PROTOCOL *loaded = 0;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = 0;
    EFI_STATUS status = u.bs->HandleProtocol(image, &loaded_guid, (void **)&loaded);
    if (!EFI_ERROR(status)) status = u.bs->HandleProtocol(loaded->DeviceHandle, &fs_guid, (void **)&fs);
    if (!EFI_ERROR(status)) status = fs->OpenVolume(fs, &u.root);
    if (EFI_ERROR(status)) return status;
    int missing[2] = {0};
    for (int slot = 0; slot < 2; ++slot) {
        u32 size = 0;
        status = read_file(&u, slots[slot], u.records[slot], JUP_SLOT_SIZE, &size);
        missing[slot] = status == EFI_NOT_FOUND;
        if (!EFI_ERROR(status) && size == JUP_SLOT_SIZE) u.valid[slot] = verify_slot(&u, slot, u.records[slot]);
    }
    if (!u.valid[0] && !u.valid[1] && missing[0] && missing[1]) {
        /* One-time compatibility with media made before slot metadata existed. */
        u8 *record = u.records[0];
        u32 kernel_size = 0, rootfs_size = 0;
        status = read_file(&u, kernel_a, 0, JUP_BUILD_LIMIT, &kernel_size);
        if (!EFI_ERROR(status)) status = read_file(&u, rootfs_a, 0, JUP_BUILD_LIMIT, &rootfs_size);
        if (!EFI_ERROR(status) && kernel_size >= 64 && kernel_size <= JUP_BUILD_LIMIT - 16 &&
            rootfs_size && rootfs_size <= JUP_BUILD_LIMIT - 16 - kernel_size) {
            for (u32 i = 0; i < 8; ++i) record[i] = (u8)"JCOSSLO1"[i];
            jup_put64(record + 8, 1);
            jup_put32(record + 16, kernel_size);
            jup_put32(record + 20, rootfs_size);
            status = hash_file(&u, kernel_a, kernel_size, record + 24);
            if (!EFI_ERROR(status)) status = hash_file(&u, rootfs_a, rootfs_size, record + 56);
            if (!EFI_ERROR(status)) {
                record_crc(record);
                u.valid[0] = 1;
                u.legacy = 1;
            }
        }
    }
    if (!u.valid[0] && !u.valid[1]) {
        u.root->Close(u.root);
        return EFI_LOAD_ERROR;
    }
    u.active = u.valid[1] && (!u.valid[0] || jup_get64(u.records[1] + 8) > jup_get64(u.records[0] + 8));
    if (uart_init()) serve(&u);
    *kernel = kernels[u.active];
    *rootfs = archives[u.active];
    return u.root->Close(u.root);
}
