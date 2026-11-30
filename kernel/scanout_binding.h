#ifndef JAOS_SCANOUT_BINDING_H
#define JAOS_SCANOUT_BINDING_H
#include "scanout_memory.h"
#include "pci_assignment.h"

/* Kernel-only, retained correlation of an imported CPU span with a GPU span.
 * A trusted hardware observer supplies the translation. Bounds checks here do
 * not establish VRAM ownership, program a mapping, or prove device completion.
 * Callers serialize publication/admission; all storage is zeroed and immovable.
 * The assignment child and imported device pin remain until reboot. There is
 * deliberately no detach, reset, reassignment or physical release operation. */
#define SCANOUT_BINDING_LIMIT 32U
typedef struct {
    u64 cpu_base,gpu_base,bytes;
    u64 window_cpu_base,window_gpu_base,window_bytes;
} ScanoutTranslation;

typedef struct ScanoutBinding {
    const struct ScanoutBinding *self;
    ScanoutMemoryBacking *backing;
    PciAssignment *assignment;
    u64 assignment_id,owner,arena_id,block;
    PciDevice device;
    ScanoutTranslation translation;
    bool child_pinned,closed;
} ScanoutBinding;

bool scanout_binding_import(ScanoutBinding*,ScanoutMemoryBacking*,PciAssignment*,
    Process *owner,CapabilityHandle,const ScanoutTranslation*);
/* Metadata queries use the registered assignment/enumeration, never PCI config
 * reads or GPU IO. Valid retained identity survives capability revocation and
 * assignment quarantine. It alone is not permission to operate the device. */
bool scanout_binding_valid(const ScanoutBinding*);
bool scanout_binding_matches(const ScanoutBinding*,const ScanoutMemoryBacking*,const ScanoutTranslation*);
/* Recovery admission is only one precondition of the independently budgeted
 * rescue lane. It never unquarantines an assignment or issues a capability. */
bool scanout_binding_admitted(const ScanoutBinding*,bool recovery);
bool scanout_binding_close(ScanoutBinding*);
#endif
