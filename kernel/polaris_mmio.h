#ifndef JA_OS_POLARIS_MMIO_H
#define JA_OS_POLARIS_MMIO_H
#include "display_probe.h"
#include "polaris_profile.h"
#include "pci_assignment.h"
#include "vmm.h"
#include "amd_polaris_registers.h"
#include "polaris_link_protocol.h"
#include "polaris_timing_protocol.h"
#include "polaris_vertical_protocol.h"
#include "polaris_vtotal_protocol.h"
#include "polaris_dp_protocol.h"
#include "polaris_memory_map.h"
#include "polaris_reservation.h"
#include "polaris_vm.h"
#include "polaris_engine.h"
#include "polaris_surfaces.h"
#include "polaris_pipe_state.h"

#define POLARIS_MMIO_PAGE_COUNT 4U
#define POLARIS_MMIO_BINDING_CAPACITY 4U
#define POLARIS_MMIO_HOLD_CAPACITY 16U
/* Reserved in the existing, shared supervisor-only PML4 slot zero. */
#define POLARIS_MMIO_WINDOW_BASE 0x0000006000000000ULL
#define POLARIS_MMIO_WINDOW_STRIDE 0x10000ULL

typedef struct {
    const PolarisHardwareProfile *profile;
    BootDisplayBar bar;
    u32 page_offsets[POLARIS_MMIO_PAGE_COUNT];
    u32 page_count;
    u16 command;
    u16 pmcsr;
    u8 pm_offset;
} PolarisMmioPlan;

typedef struct {
    PciAssignment *assignment;
    Process *owner;
    VmPageMap *map;
    u64 identity;
    u64 assignment_id;
    u64 owner_id;
    frame_t root_frame;
    u64 virtual_base;
    PolarisMmioPlan plan;
    u32 mapped_pages;
    u32 link_mapped_pages;
    u32 engine_mapped_pages;
    u32 active_holds;
    bool location_mapped;
    bool memory_mapped;
    bool reservation_mapped;
    bool vm_mapped;
    bool inventory_prepared;
    bool pipe_state_prepared;
    bool child_pinned;
    bool access_pinned;
    bool prepared;
    bool closing;
    bool poisoned;
    bool supervised, rebind_enabled, recovery_armed;
    u32 rebind_next,vtotal_next;
    bool vtotal_enabled,dp_enabled;
    u32 dp_next,dp_stream_word;
    bool dp_stream_valid;
    bool initialized;
} PolarisMmioBinding;

typedef struct {
    PolarisMmioBinding *binding;
    u64 binding_identity;
    u64 identity;
    bool initialized;
} PolarisMmioHold;

/* Kernel operation retention only, never GPU-read permission. Holds prevent
 * leaf removal even after owner death/quarantine. IDs reject stale releases
 * after token/binding storage reuse. Caller storage must remain valid until
 * successful release; release only after the retained CPU operation stops.
 * No raw address, register load or hardware completion proof is exposed. */
u64 polaris_mmio_binding_identity(const PolarisMmioBinding *binding);
bool polaris_mmio_hold_acquire(PolarisMmioHold *hold, PolarisMmioBinding *binding,
    u64 expected_binding_identity, Process *owner, u64 *out_identity);
bool polaris_mmio_hold_release(PolarisMmioHold *hold, u64 expected_hold_identity);
u32 polaris_mmio_hold_count(void);
/* Kernel-only bring-up semantic load under an exact retained hold. Requires
 * active kernel CR3 and enabled interrupts; no raw offset or user mapping.
 * The experiment controller owns pipe selection/state and total read budget. */
bool polaris_mmio_read_held(PolarisMmioHold *hold, u64 expected_hold_identity,
    Process *owner, u32 pipe, PolarisDisplayRegister field, u32 *out);

bool polaris_mmio_read_witness_held(PolarisMmioHold *hold,u64 expected_hold_identity,
    Process *owner,u32 pipe,PolarisPlaneWitnessRegister field,u32 *out);

/* Optional fifth RO/NX/UC page, for the two fixed GMC/HDP location fields.
 * Separate from the four-page pipe plan. No hold may exist during preparation. */
typedef enum {
    POLARIS_LOCATION_MC_FB = 0,
    POLARIS_LOCATION_HDP_BASE,
    POLARIS_LOCATION_COUNT
} PolarisLocationRegister;
bool polaris_mmio_prepare_location(PolarisMmioBinding *binding, const BootInfo *boot,
    Process *owner, u64 expected_binding_identity);
bool polaris_mmio_read_location_held(PolarisMmioHold *hold, u64 expected_hold_identity,
    Process *owner, PolarisLocationRegister field, u32 *out);

/* Diagnostic-only optional RO/NX/UC size page. Mutually exclusive with native
 * write admission and link capture. No raw register offsets or user mappings. */
bool polaris_mmio_prepare_memory(PolarisMmioBinding*,const BootInfo*,Process*,u64);
bool polaris_mmio_read_memory_held(PolarisMmioHold*,u64,Process*,PolarisMemoryField,u32*);
/* Diagnostic-only page zero for D1VGA_CONTROL; viewport uses existing pipe0
 * page. Memory preparation is required; link/native write admission is denied. */
bool polaris_mmio_prepare_reservation(PolarisMmioBinding*,const BootInfo*,Process*,u64);
bool polaris_mmio_read_reservation_held(PolarisMmioHold*,u64,Process*,u32,u32*);

/* Read-only inherited VM configuration page. Requires memory preparation;
 * exclusive with reservation/link/native admission. No table contents access. */
bool polaris_mmio_prepare_vm(PolarisMmioBinding*,const BootInfo*,Process*,u64);
bool polaris_mmio_read_vm_held(PolarisMmioHold*,u64,Process*,u32,u32*);

/* Diagnostic-only four fixed RO pages;memory/VM preparation required. No
 * writes, raw addresses or engine-stop/completion authority are exposed. */
bool polaris_mmio_prepare_engine(PolarisMmioBinding*,const BootInfo*,Process*,u64);
bool polaris_mmio_read_engine_held(PolarisMmioHold*,u64,Process*,u32,u32*);

/* Explicit diagnostic union of existing selectors. Requires all eleven
 * engine-inventory RO leaves, no hold and no native/link/reservation mode.
 * Adds no mappings. VGA uses the already mapped engine page zero. */
bool polaris_mmio_prepare_inventory(PolarisMmioBinding*,const BootInfo*,Process*,u64);
/* Explicit RO diagnostic mode over the eleven existing leaves. No promotion,
 * new page, native opcode, raw address or power transition is available. */
bool polaris_mmio_prepare_pipe_state(PolarisMmioBinding*,const BootInfo*,Process*,u64);
bool polaris_mmio_read_pipe_state_held(PolarisMmioHold*,u64,Process*,u32,PolarisPipeStateField,u32*);

/* Fixed display surface/cursor selectors in the four existing RO pipe pages.
 * Supervised diagnostic binding only; no link/VM/native-write admission. */
bool polaris_mmio_read_surface_held(PolarisMmioHold*,u64,Process*,u32,u32,u32*);

/* Three optional RO/NX/UC pages for fixed seven-backend/six-frontend DIG fields.
 * No hold during preparation. No device read until an exact retained hold. */
bool polaris_mmio_prepare_links(PolarisMmioBinding *binding,const BootInfo *boot,
    Process *owner,u64 expected_binding_identity);
bool polaris_mmio_read_link_held(PolarisMmioHold *hold,u64 identity,Process *owner,
    u32 unit,PolarisLinkRegister field,u32 *out);

/* Fixed CRTC0/FE2 fields in the same seven existing RO pages. */
bool polaris_mmio_read_timing_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out);

/* Three fixed CRTC0 vertical-total fields, existing RO page only. */
bool polaris_mmio_read_stream_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out);
bool polaris_mmio_read_vertical_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out);

/* Permanent admission closure; safe without active kernel CR3. Cleanup also
 * closes admission before attempting teardown and refuses while holds remain. */
bool polaris_mmio_close(PolarisMmioBinding *binding);

/* Pure preparation plan for the identified board candidate. Requires an exact,
 * complete one-descriptor firmware BAR5 response, current D0/decode observation
 * and all semantic fields in bounds. This is not a safe-read qualification. */
bool polaris_mmio_plan(const BootInfo *boot, const PciDevice *device,
    const DisplayProbeInfo *info, u16 pmcsr, PolarisMmioPlan *out);

/* Kernel-only staging: no capability, read function, activation or user mapping.
 * Creates supervisor-only RO/NX/UC leaves for the four required register pages.
 * Caller must be on the active kernel page map, UP/no-PCID. There are no PCI
 * writes, BAR sizing, MMIO transactions or scanout changes.
 * false may retain a registered cleanup record and both assignment pins. */
bool polaris_mmio_prepare(PolarisMmioBinding *binding, const BootInfo *boot,
    PciAssignment *assignment, Process *owner, CapabilityHandle assignment_handle);
/* Restricted supervised retained-scanout lane. No userspace MMIO grant.
 * Kernel owns the assignment. Promote pipe0 DCP leaf only after retirement.
 * Optional DP admission additionally promotes the exact profile DIG2 leaf;
 * all other optional link pages stay RO. Mixed vertical/DP rounds are refused.
 * Exactly HIGH/LOW once per primary/recovery round, fixed recorded GPU base.
 * One recovery round uses existing pins while parent stays QUARANTINED. */
bool polaris_mmio_prepare_supervised(PolarisMmioBinding *binding,const BootInfo *boot,
    PciAssignment *assignment,CapabilityHandle assignment_handle);
bool polaris_mmio_enable_rebind(PolarisMmioHold *hold,u64 identity);
bool polaris_mmio_arm_recovery(PolarisMmioHold *hold,u64 identity);
bool polaris_mmio_enable_vtotal(PolarisMmioHold *hold,u64 identity,const u32 snapshot[POLARIS_VERTICAL_VALUES]);
bool polaris_mmio_vtotal_read(PolarisMmioHold *hold,u64 identity,u32 field,u32 *out);
bool polaris_mmio_vtotal_write(PolarisMmioHold *hold,u64 identity,u32 field,u32 value);
bool polaris_mmio_rebind_write(PolarisMmioHold *hold,u64 identity,PolarisDisplayRegister field,u32 value);
/* Named display0..14,witness15..17,location18..19; fixed pipe0 only. */
bool polaris_mmio_rebind_read(PolarisMmioHold *hold,u64 identity,u32 selector,u32 *out);

bool polaris_mmio_enable_dp(PolarisMmioHold*,u64,const u32 snapshot[POLARIS_STREAM_VALUES]);
bool polaris_mmio_dp_read(PolarisMmioHold*,u64,u32,u32*);
bool polaris_mmio_dp_write(PolarisMmioHold*,u64,u32,u32);

bool polaris_mmio_binding_valid(const PolarisMmioBinding *binding);
bool polaris_mmio_binding_prepared(const PolarisMmioBinding *binding);
u32 polaris_mmio_binding_count(void);
/* Retryable after owner death/quarantine. Removes leaves before releasing pins.
 * Never frees MMIO frames. Unexpected identity/leaf changes retain the record.
 * Exported kernel page-table scaffolding is bounded and boot-pinned by the VMM. */
bool polaris_mmio_cleanup(PolarisMmioBinding *binding);
#endif
