/* Host file/16550 doubles exercise the production UEFI receiver and slot commit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../loader/serial_update.h"

typedef struct {
    EFI_FILE_PROTOCOL protocol;
    FILE *file;
    char path[1024];
} HostFile;

static char directory[800];
static FILE *incoming, *outgoing;
static u8 scratch, line_control;
static int writes, flushes, fail_at, crash_at, flush_at;
static UINTN current_tpl;
static EFI_LOADED_IMAGE_PROTOCOL loaded;
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL fs;
static HostFile root;

static EFI_STATUS close_file(EFI_FILE_PROTOCOL *self) {
    HostFile *h = (HostFile *)self;
    if (h == &root) return EFI_SUCCESS;
    int result = fclose(h->file);
    free(h);
    return result ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS delete_file(EFI_FILE_PROTOCOL *self) {
    HostFile *h = (HostFile *)self;
    fclose(h->file);
    int result = remove(h->path);
    free(h);
    return result ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS read_file(EFI_FILE_PROTOCOL *self, UINTN *count, void *data) {
    HostFile *h = (HostFile *)self;
    *count = fread(data, 1, (size_t)*count, h->file);
    return ferror(h->file) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS write_file(EFI_FILE_PROTOCOL *self, UINTN *count, void *data) {
    HostFile *h = (HostFile *)self;
    ++writes;
    if (writes == crash_at) {
        fflush(h->file);
        exit(77);
    }
    if (writes == fail_at) return EFI_DEVICE_ERROR;
    *count = fwrite(data, 1, (size_t)*count, h->file);
    return ferror(h->file) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS position(EFI_FILE_PROTOCOL *self, u64 offset) {
    return fseek(((HostFile *)self)->file, (long)offset, SEEK_SET) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS info(EFI_FILE_PROTOCOL *self, EFI_GUID *guid, UINTN *size, void *data) {
    (void)guid;
    if (*size < sizeof(EFI_FILE_INFO_PREFIX)) {
        *size = sizeof(EFI_FILE_INFO_PREFIX);
        return EFI_BUFFER_TOO_SMALL;
    }
    HostFile *h = (HostFile *)self;
    long saved = ftell(h->file);
    fseek(h->file, 0, SEEK_END);
    EFI_FILE_INFO_PREFIX *prefix = data;
    prefix->Size = sizeof(*prefix);
    prefix->FileSize = (u64)ftell(h->file);
    prefix->PhysicalSize = prefix->FileSize;
    fseek(h->file, saved, SEEK_SET);
    return EFI_SUCCESS;
}

static EFI_STATUS flush(EFI_FILE_PROTOCOL *self) {
    if (++flushes == flush_at) return EFI_DEVICE_ERROR;
    return fflush(((HostFile *)self)->file) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS open_file(EFI_FILE_PROTOCOL *self, EFI_FILE_PROTOCOL **out, CHAR16 *path, u64 mode, u64 attr) {
    (void)self;
    (void)attr;
    if (current_tpl) exit(3);
    HostFile *h = calloc(1, sizeof(*h));
    if (!h) return EFI_OUT_OF_RESOURCES;
    char name[100];
    u32 i = 0;
    if (*path == '\\') ++path;
    while (*path && i < sizeof(name) - 1) name[i++] = (char)*path++;
    name[i] = 0;
    snprintf(h->path, sizeof(h->path), "%s/%s", directory, name);
    h->file = fopen(h->path, mode & EFI_FILE_MODE_WRITE ? "r+b" : "rb");
    if (!h->file && (mode & EFI_FILE_MODE_CREATE)) h->file = fopen(h->path, "w+b");
    if (!h->file) {
        free(h);
        return EFI_NOT_FOUND;
    }
    h->protocol.Close = close_file;
    h->protocol.Delete = delete_file;
    h->protocol.Read = read_file;
    h->protocol.Write = write_file;
    h->protocol.GetInfo = info;
    h->protocol.SetPosition = position;
    h->protocol.Flush = flush;
    *out = &h->protocol;
    return EFI_SUCCESS;
}

static EFI_STATUS open_volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *self, EFI_FILE_PROTOCOL **out) {
    (void)self;
    *out = &root.protocol;
    return EFI_SUCCESS;
}

static EFI_STATUS handle(EFI_HANDLE image, EFI_GUID *guid, void **out) {
    (void)guid;
    *out = image == (void *)1 ? (void *)&loaded : (void *)&fs;
    return EFI_SUCCESS;
}

static EFI_STATUS allocate(u32 type, UINTN size, void **out) {
    (void)type;
    *out = malloc((size_t)size);
    return *out ? EFI_SUCCESS : EFI_OUT_OF_RESOURCES;
}

static EFI_STATUS release(void *data) {
    free(data);
    return EFI_SUCCESS;
}

static EFI_STATUS stall(UINTN delay) {
    (void)delay;
    return EFI_SUCCESS;
}

static EFI_STATUS watchdog(UINTN a, u64 b, UINTN c, CHAR16 *d) {
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return EFI_SUCCESS;
}

u8 jup_test_in8(u16 port) {
    if (port == 0x3FF) return scratch;
    if (port == 0x3FD) {
        int byte = fgetc(incoming);
        if (byte != EOF) ungetc(byte, incoming);
        /* Like a firmware terminal callback, steal pending input unless the
         * receiver excludes notifications. TX polling is allowed at low TPL. */
        if (byte != EOF && current_tpl < 16) return 0x20;
        return byte == EOF ? 0x20 : 0x21;
    }
    if (port == 0x3F8) return (u8)fgetc(incoming);
    return 0;
}

static UINTN raise_tpl(UINTN tpl) {
    UINTN previous = current_tpl;
    current_tpl = tpl;
    return previous;
}

static void restore_tpl(UINTN tpl) {
    current_tpl = tpl;
}

void jup_test_out8(u16 port, u8 value) {
    if (port == 0x3FF) scratch = value;
    if (port == 0x3FB) line_control = value;
    if (port == 0x3F8 && !(line_control & 0x80)) {
        fputc(value, outgoing);
        fflush(outgoing);
    }
}

int main(int argc, char **argv) {
    if (argc != 5 || strlen(argv[1]) >= sizeof(directory)) return 2;
    strcpy(directory, argv[1]);
    incoming = fopen(argv[2], "rb");
    outgoing = fopen(argv[3], "wb");
    if (!incoming || !outgoing) return 2;
    if (sscanf(argv[4], "fail:%d", &fail_at) != 1 && sscanf(argv[4], "crash:%d", &crash_at) != 1)
        (void)sscanf(argv[4], "flush:%d", &flush_at);
    root.protocol.Open = open_file;
    root.protocol.Close = close_file;
    loaded.DeviceHandle = (void *)2;
    fs.OpenVolume = open_volume;
    EFI_BOOT_SERVICES bs = {0};
    bs.HandleProtocol = handle;
    bs.RaiseTPL = raise_tpl;
    bs.RestoreTPL = restore_tpl;
    bs.AllocatePool = allocate;
    bs.FreePool = release;
    bs.Stall = stall;
    bs.SetWatchdogTimer = watchdog;
    EFI_SYSTEM_TABLE st = {0};
    st.BootServices = &bs;
    CHAR16 *kernel = 0, *archive = 0;
    EFI_STATUS status = jup_prepare((void *)1, &st, &kernel, &archive);
    printf("status=%llx kernel=", status);
    if (kernel) while (*kernel) putchar((char)*kernel++);
    printf(" archive=");
    if (archive) while (*archive) putchar((char)*archive++);
    printf(" writes=%d flushes=%d\n", writes, flushes);
    fclose(incoming);
    fclose(outgoing);
    return EFI_ERROR(status) ? 1 : 0;
}
