/* Actual binding/plan/firmware decoders; routing/VM doubles inject failures.
 * No GPU or CPU MMIO access occurs. Leaf flags get independent production-VMM
 * coverage in vmm_device_test.c; real assignment taint gets QEMU coverage. */
#include <stdio.h>
#include "../../kernel/tests/polaris_vtotal_actual_fixture.h"
#include "../../kernel/framebuffer.h"
#include "../../kernel/display.h"
#include <string.h>
#include "../../kernel/tests/polaris_mmio_fixture.h"
#include "../../kernel/tests/polaris_mmio_plan_test.h"
#include "../../kernel/address_space.h"
#include "../../kernel/arch.h"
#include "../../kernel/physmap.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "binding line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static BootInfo boot;
static PciDevice device;
static DisplayProbeInfo info;
static u8 config[PCI_CONFIG_SPACE_SIZE];
static BootMemoryDescriptor memory;
static Process owner;
static FramebufferScanoutState native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
static DisplayLeaseState native_lease=DISPLAY_LEASE_KERNEL;
static u32 store_calls;
static u64 stored_address;
static u32 stored_value;
static const u32 *watched_ledger;
static u32 expected_ledger;
static bool ledger_violation;
Process *process_kernel(void) {return &owner;}
void framebuffer_scanout_status(FramebufferScanoutStatus *s) {s->state=native_scanout;s->kernel_writers=0;}
bool framebuffer_writers_idle(void) {return true;}
DisplayLeaseState display_direct_state(void) {return native_lease;}
void device_mmio_store32(u64 address,u32 value) {if(watched_ledger && *watched_ledger!=expected_ledger)ledger_violation=true;++store_calls;stored_address=address;stored_value=value;}

static PciAssignment assignment;
static AddressSpace kernel;
static bool exited, supported = true, wrong_context, fail_child, fail_access;
static bool fail_access_release, fail_child_release, change_after_map, corrupt_unmap_result;
static u32 map_calls, unmap_calls, config_reads, fail_map, fail_unmap, corrupt_at;
static u64 alias;
static bool change_location,change_memory,change_reservation,change_vm,change_engine;
static bool load_interrupts = true;
static u32 load_calls;
static u64 load_address;
bool device_mmio_interrupts_enabled(void) { return load_interrupts; }
static u32 load_value=0x12345678U;
u32 device_mmio_load32(u64 address) {
    ++load_calls; load_address = address; return load_value;
}
typedef struct { u64 address; frame_t frame; vm_flags_t flags; bool present; } Leaf;
static Leaf leaves[16];
void interrupts_disable(void) {}
void interrupts_enable(void) {}
u64 arch_read_cr3(void) { return wrong_context ? 0x8000ULL : frame_to_phys(kernel.page_map.root_frame); }
u64 arch_read_cr4(void) { return 0; }
frame_t phys_to_frame(u64 p) { return p / VM_PAGE_SIZE; }
u64 frame_to_phys(frame_t f) { return f * VM_PAGE_SIZE; }
AddressSpace *address_space_kernel(void) { return &kernel; }
bool vmm_device_memory_supported(void) { return supported; }
bool process_storage_in_use(const Process *p) { return p == &owner; }
bool process_exit_info(const Process *p, ProcessExitInfo *exit) { (void)exit; return p == &owner && exited; }
bool pci_device_is_enumerated(const PciDevice *p) { return p == &device; }
bool pci_address_valid(PciAddress a) { return a.device < 32U && a.function < 8U; }
u8 pci_config_read8(PciAddress a, u16 o) { (void)a; ++config_reads; return config[o]; }
u16 pci_config_read16(PciAddress a, u16 o) {
    return (u16)pci_config_read8(a, o) | ((u16)pci_config_read8(a, o + 1U) << 8);
}
u32 pci_config_read32(PciAddress a, u16 o) {
    return (u32)pci_config_read16(a, o) | ((u32)pci_config_read16(a, o + 2U) << 16);
}
bool pci_assignment_valid(const PciAssignment *a) { return a == &assignment && a->initialized; }
DeviceResource *pci_assignment_resource(PciAssignment *a) { return pci_assignment_valid(a) ? &a->resource : 0; }
u64 pci_assignment_owner_process_id(const PciAssignment *a) { return pci_assignment_valid(a) ? a->owner_process_id : 0; }
PciAssignmentState pci_assignment_state(const PciAssignment *a) { return pci_assignment_valid(a) ? a->state : PCI_ASSIGNMENT_INVALID; }
const PciDevice *pci_assignment_enumerated_device(const PciAssignment *a) { return pci_assignment_valid(a) ? &device : 0; }
bool pci_assignment_authorized(PciAssignment *a, Process *p, CapabilityHandle h) {
    return pci_assignment_valid(a) && p == &owner && h == 17U && a->state == PCI_ASSIGNMENT_ASSIGNED &&
        a->owner_process_id == p->id;
}
bool pci_assignment_dma_gate_active(const PciAssignment *a) { return a->dma_gate_active; }
bool pci_assignment_note_inherited_bus_master(PciAssignment *a, u64 id) {
    if (!pci_assignment_valid(a) || a->owner_process_id != id || a->state != PCI_ASSIGNMENT_ASSIGNED) return false;
    a->bus_master_exposed = true; return true;
}
bool pci_assignment_child_acquire(PciAssignment *a, Process *p, CapabilityHandle h) {
    if (fail_child || !pci_assignment_authorized(a, p, h)) return false;
    ++a->child_resource_count; return true;
}
bool pci_assignment_access_acquire(PciAssignment *a, u64 id) {
    if (fail_access || !pci_assignment_valid(a) || a->owner_process_id != id) return false;
    ++a->active_access_count; return true;
}
bool pci_assignment_access_release(PciAssignment *a, u64 id) {
    if (fail_access_release || !pci_assignment_valid(a) || a->owner_process_id != id || !a->active_access_count) return false;
    --a->active_access_count; return true;
}
bool pci_assignment_child_release(PciAssignment *a, u64 id) {
    if (fail_child_release || !pci_assignment_valid(a) || a->owner_process_id != id || !a->child_resource_count) return false;
    --a->child_resource_count; return true;
}
bool vmm_query_page(const VmPageMap *m, u64 address, frame_t *f, vm_flags_t *flags) {
    if (m != &kernel.page_map) return false;
    if (address == alias && alias) return true;
    for (u32 i = 0; i < 16U; ++i) {
        if (!leaves[i].present || leaves[i].address != address) continue;
        if (f) *f = leaves[i].frame;
        if (flags) *flags = leaves[i].flags;
        return true;
    }
    return false;
}
bool vmm_set_writable(VmPageMap *map,u64 address,frame_t expected,vm_flags_t expected_flags,bool writable) {
    frame_t frame;vm_flags_t flags;
    if (!vmm_query_page(map,address,&frame,&flags) || frame!=expected || flags!=expected_flags) return false;
    for (u32 i=0;i<16;++i) if (leaves[i].present && leaves[i].address==address) {
        if (writable) leaves[i].flags|=VM_WRITE;else leaves[i].flags&=~VM_WRITE;
        return true;
    }
    return false;
}
bool vmm_map_page(VmPageMap *m, u64 address, frame_t f, vm_flags_t flags) {
    ++map_calls;
    if (map_calls == fail_map || m != &kernel.page_map || flags != VM_DEVICE ||
        address < POLARIS_MMIO_WINDOW_BASE || address >= POLARIS_MMIO_WINDOW_BASE + 0x40000ULL ||
        vmm_query_page(m, address, 0, 0)) return false;
    if (change_location && map_calls == 5U) config[8]++;
    if (change_memory && map_calls == 6U) config[8]++;
    if ((change_reservation || change_vm) && map_calls == 7U) config[8]++;
    if (change_engine && map_calls==8U) config[8]++;
    if (change_after_map && map_calls == 4U) config[8]++; /* identity drift after leaves */
    for (u32 i = 0; i < 16U; ++i) {
        if (leaves[i].present) continue;
        leaves[i] = (Leaf){address, f, flags, true}; return true;
    }
    return false;
}
bool vmm_unmap_page(VmPageMap *m, u64 address, frame_t *old) {
    ++unmap_calls;
    if (unmap_calls == fail_unmap || m != &kernel.page_map ||
        !assignment.active_access_count || !assignment.child_resource_count) return false;
    for (u32 i = 0; i < 16U; ++i) {
        if (!leaves[i].present || leaves[i].address != address) continue;
        *old = leaves[i].frame + ((corrupt_unmap_result && (!corrupt_at || unmap_calls==corrupt_at)) ? 1U : 0U); leaves[i].present = false; return true;
    }
    return false;
}
static bool reset(void) {
    if (polaris_mmio_binding_count()) return false;
    memset(leaves, 0, sizeof(leaves));
    memset(&owner, 0, sizeof(owner)); owner.id = 9U; owner.initialized = true;
    memset(&assignment, 0, sizeof(assignment));
    assignment.resource.id = 101U; assignment.initialized = true;
    assignment.state = PCI_ASSIGNMENT_ASSIGNED; assignment.owner_process_id = owner.id;
    memset(&kernel, 0, sizeof(kernel)); kernel.page_map.root_frame = 5U;
    memset(&memory, 0, sizeof(memory));
    memory.type = 11U; memory.physical_start = 0x63400000ULL; memory.number_of_pages = 64U;
    change_location=change_memory=change_reservation=change_vm=change_engine=false;corrupt_at=0;
    supported = true; exited = wrong_context = fail_child = fail_access = false;
    fail_access_release = fail_child_release = change_after_map = corrupt_unmap_result = false;
    map_calls = unmap_calls = config_reads = fail_map = fail_unmap = 0; alias = 0;
    if (!polaris_mmio_fixture(&boot, &device, &info, config)) return false;
    boot.memory_map = (u64)&memory; boot.memory_map_size = sizeof(memory);
    boot.memory_map_descriptor_size = sizeof(memory);
    return true;
}
static bool empty(void) {
    if (polaris_mmio_binding_count() || polaris_mmio_hold_count() ||
        assignment.child_resource_count || assignment.active_access_count)
        return false;
    for (u32 i = 0; i < 16U; ++i) if (leaves[i].present) return false;
    return true;
}
int main(int argc, char **argv) {
    CHECK(polaris_mmio_plan_test());
    CHECK(!polaris_mmio_binding_valid((void *)1));
    CHECK(!polaris_mmio_binding_prepared((void *)1));
    CHECK(!polaris_mmio_cleanup((void *)1));
    PolarisMmioBinding b, duplicate;
    if(argc==2 && strlen(argv[1])==14 && strncmp(argv[1],"engine-poison",13)==0){
        u32 prefix=(u32)(argv[1][13]-'0');CHECK(prefix<4);
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
        corrupt_unmap_result=true;corrupt_at=prefix+1;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && b.engine_mapped_pages==3-prefix &&
            b.vm_mapped && b.memory_mapped && b.location_mapped && b.mapped_pages==4 &&
            assignment.active_access_count==1 && assignment.child_resource_count==1);
        corrupt_unmap_result=false;CHECK(!polaris_mmio_cleanup(&b) && unmap_calls==prefix+1);
        puts("PASS: engine inconsistent committed unmap at selected prefix retains remaining leaves and both pins;no replay.");return 0;
    }
    if(argc==2 && strcmp(argv[1],"vm-poison")==0){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
        corrupt_unmap_result=true;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && !b.vm_mapped &&
            b.memory_mapped && b.location_mapped && b.mapped_pages==4 &&
            assignment.active_access_count==1 && assignment.child_resource_count==1);
        corrupt_unmap_result=false;CHECK(!polaris_mmio_cleanup(&b) && unmap_calls==1);
        puts("PASS: VM-page inconsistent committed unmap retains memory/location/pipe leaves and both pins;no replay.");return 0;
    }
    if(argc==2 && strcmp(argv[1],"reservation-poison")==0){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
        corrupt_unmap_result=true;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && !b.reservation_mapped &&
            b.memory_mapped && b.location_mapped && b.mapped_pages==4 &&
            assignment.active_access_count==1 && assignment.child_resource_count==1);
        corrupt_unmap_result=false;CHECK(!polaris_mmio_cleanup(&b) && unmap_calls==1);
        puts("PASS: reservation-page inconsistent committed unmap retains memory/location/pipe leaves and both pins;no replay.");return 0;
    }
    if(argc==2 && strcmp(argv[1],"memory-poison")==0){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        corrupt_unmap_result=true;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && !b.memory_mapped &&
            b.location_mapped && b.mapped_pages==4 && assignment.active_access_count==1);
        corrupt_unmap_result=false;CHECK(!polaris_mmio_cleanup(&b) && unmap_calls==1);
        puts("PASS: memory-page inconsistent committed unmap retains location/pipe leaves and assignment pins;no replay.");return 0;
    }
    if (argc==2 && strcmp(argv[1],"location-poison")==0) {
        CHECK(reset());
        CHECK(polaris_mmio_prepare(&b,&boot,&assignment,&owner,17U));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,polaris_mmio_binding_identity(&b)));
        corrupt_unmap_result=true;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && !b.location_mapped &&
            b.mapped_pages==4 && assignment.active_access_count==1 && assignment.child_resource_count==1);
        corrupt_unmap_result=false;
        CHECK(!polaris_mmio_cleanup(&b) && unmap_calls==1);
        puts("PASS: inconsistent global-page unmap retains poisoned binding, four pipe leaves and both pins.");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "poison") == 0) {
        CHECK(reset());
        CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
        corrupt_unmap_result = true;
        CHECK(!polaris_mmio_cleanup(&b) && b.poisoned && b.mapped_pages == 3U &&
            !polaris_mmio_binding_prepared(&b) && polaris_mmio_binding_valid(&b) &&
            assignment.active_access_count == 1U && assignment.child_resource_count == 1U);
        corrupt_unmap_result = false;
        CHECK(!polaris_mmio_cleanup(&b) && unmap_calls == 1U);
        puts("PASS: inconsistent committed unmap poisons record; remaining leaves and both pins stay retained.");
        return 0;
    }
    {
    /* All six display pipes use existing RO leaves. No mapping or store added. */
    CHECK(reset());owner.kernel=true;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    PolarisMmioHold sh;u64 sid;u32 sv;
    CHECK(polaris_mmio_hold_acquire(&sh,&b,b.identity,&owner,&sid));
    for(u32 pipe=0;pipe<6;++pipe)for(u32 field=0;field<POLARIS_SURFACE_FIELDS;++field){
        u32 offset;CHECK(polaris_surfaces_offset(pipe,field,0x40000,&offset));
        u32 slot=0;while(slot<4 && b.plan.page_offsets[slot]!=(offset&~0xFFFU))++slot;
        CHECK(slot<4 && polaris_mmio_read_surface_held(&sh,sid,&owner,pipe,field,&sv) && sv==load_value);
        CHECK(load_address==b.virtual_base+slot*VM_PAGE_SIZE+(offset&0xFFFU));
    }
    CHECK(load_calls==126 && map_calls==6 && !store_calls);
    for(u32 bad=0;bad<17;++bad){
        Leaf saved=leaves[0];
        if(bad==0)exited=true;if(bad==1)wrong_context=true;
        if(bad==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(bad==3)assignment.dma_gate_active=true;if(bad==4)load_interrupts=false;
        if(bad==5)leaves[0].flags|=VM_WRITE;if(bad==6)leaves[0].flags|=VM_USER;
        if(bad==7)++leaves[0].frame;if(bad==8)b.supervised=false;
        if(bad==9)b.memory_mapped=false;if(bad==10)b.vm_mapped=true;
        if(bad==11)b.reservation_mapped=true;if(bad==12)b.link_mapped_pages=3;
        sv=~0U;CHECK(!polaris_mmio_read_surface_held(&sh,sid+(bad==13),bad==14?(Process*)1:&owner,
            bad==15?6:0,bad==16?POLARIS_SURFACE_FIELDS:POLARIS_SURFACE_CURSOR_CONTROL,&sv) && !sv && load_calls==126);
        leaves[0]=saved;exited=wrong_context=false;assignment.state=PCI_ASSIGNMENT_ASSIGNED;
        assignment.dma_gate_active=false;load_interrupts=true;b.supervised=b.memory_mapped=true;
        b.vm_mapped=b.reservation_mapped=false;b.link_mapped_pages=0;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_close(&b) && !polaris_mmio_read_surface_held(&sh,sid,&owner,0,0,&sv));
    CHECK(polaris_mmio_hold_release(&sh,sid) && polaris_mmio_cleanup(&b) && empty());
    load_calls=0;
    puts("PASS: six-pipe surface/cursor selectors;126 exact RO routes;17 identity/context/owner/leaf/mode refusals;no new PTEs or stores;held cleanup;RAM doubles only.");
    }
    {
    /* Explicit joint inventory: no new leaves or native-write admission. */
    CHECK(reset());owner.kernel=true;load_calls=0;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,(Process*)1,b.identity));
    PolarisMmioHold ih;u64 iid;u32 iv;
    CHECK(polaris_mmio_hold_acquire(&ih,&b,b.identity,&owner,&iid));
    CHECK(!polaris_mmio_read_surface_held(&ih,iid,&owner,0,0,&iv));
    CHECK(!polaris_mmio_read_reservation_held(&ih,iid,&owner,0,&iv));
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_release(&ih,iid));
    CHECK(polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(map_calls==11 && !load_calls && !store_calls && b.inventory_prepared);
    CHECK(!polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_acquire(&ih,&b,b.identity,&owner,&iid));
    for(u32 pipe=0;pipe<6;++pipe)for(u32 f=0;f<POLARIS_SURFACE_FIELDS;++f){
        u32 offset;CHECK(polaris_surfaces_offset(pipe,f,0x40000,&offset));
        u32 slot=0;while(slot<4 && b.plan.page_offsets[slot]!=(offset&~0xFFFU))++slot;
        CHECK(polaris_mmio_read_surface_held(&ih,iid,&owner,pipe,f,&iv));
        CHECK(load_address==b.virtual_base+slot*VM_PAGE_SIZE+(offset&0xFFFU));
    }
    CHECK(polaris_mmio_read_reservation_held(&ih,iid,&owner,0,&iv));
    CHECK(load_address==b.virtual_base+11*VM_PAGE_SIZE+0x330);
    CHECK(polaris_mmio_read_reservation_held(&ih,iid,&owner,1,&iv));
    CHECK(load_address==b.virtual_base+0xD74);
    CHECK(load_calls==128 && map_calls==11 && !store_calls);
    for(u32 bad=0;bad<8;++bad){
        Leaf saved=leaves[7];
        if(bad==0)b.vm_mapped=false;if(bad==1)b.engine_mapped_pages=3;
        if(bad==2)b.reservation_mapped=true;if(bad==3)b.link_mapped_pages=1;
        if(bad==4)b.supervised=false;if(bad==5)leaves[7].flags|=VM_WRITE;
        if(bad==6)leaves[7].flags|=VM_USER;if(bad==7)leaves[7].frame++;
        CHECK(!polaris_mmio_read_reservation_held(&ih,iid,&owner,0,&iv) && !iv && load_calls==128);
        if(bad<5)CHECK(!polaris_mmio_read_surface_held(&ih,iid,&owner,0,0,&iv) && !iv && load_calls==128);
        leaves[7]=saved;b.vm_mapped=true;b.engine_mapped_pages=4;b.reservation_mapped=false;b.link_mapped_pages=0;b.supervised=true;
    }
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;CHECK(!polaris_mmio_enable_rebind(&ih,iid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_close(&b) && !polaris_mmio_read_reservation_held(&ih,iid,&owner,0,&iv));
    CHECK(polaris_mmio_hold_release(&ih,iid));
    fail_unmap=2;CHECK(!polaris_mmio_cleanup(&b) && b.engine_mapped_pages==3);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty() && !store_calls);
    puts("PASS: explicit joint read mode;eleven existing RO leaves;128 surface/VGA routes;mode/leaf refusals;held and partial cleanup;no native promotion.");
    load_calls=0;
    }
    {
    /* Explicit pipe-state mode: power triples use existing engine page zero. */
    CHECK(reset());owner.kernel=true;load_calls=0;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_inventory(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,(Process*)1,b.identity));
    PolarisMmioHold ph;u64 pid;u32 pv;
    CHECK(polaris_mmio_hold_acquire(&ph,&b,b.identity,&owner,&pid));
    CHECK(!polaris_mmio_read_pipe_state_held(&ph,pid,&owner,0,0,&pv) && !pv && !load_calls);
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_release(&ph,pid));
    CHECK(polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_pipe_state(&b,&boot,&owner,b.identity));
    CHECK(map_calls==11 && !load_calls && !store_calls);
    CHECK(polaris_mmio_hold_acquire(&ph,&b,b.identity,&owner,&pid));
    const u32 bases[6]={0x1A00,0x1C00,0x1E00,0x4000,0x4200,0x4400};
    for(u32 pipe=0;pipe<6;++pipe)for(u32 f=0;f<7;++f){
        u32 offset=f<3?0xB00+12*pipe+4*f:4*(bases[pipe]+(f==3?0x19C:f==4?0:f==5?0x66:0x11));
        u32 slot=11;
        if(f>=3){slot=0;while(slot<4 && b.plan.page_offsets[slot]!=(offset&~0xFFFU))++slot;CHECK(slot<4);}
        CHECK(polaris_mmio_read_pipe_state_held(&ph,pid,&owner,pipe,(PolarisPipeStateField)f,&pv) && pv==load_value);
        CHECK(load_address==b.virtual_base+slot*VM_PAGE_SIZE+(offset&0xFFFU));
    }
    CHECK(load_calls==42 && map_calls==11 && !store_calls);
    for(u32 bad=0;bad<24;++bad){
        Leaf saved=leaves[7];
        if(bad==0)exited=true;if(bad==1)wrong_context=true;
        if(bad==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(bad==3)assignment.dma_gate_active=true;if(bad==4)load_interrupts=false;
        if(bad==5)leaves[7].flags|=VM_WRITE;if(bad==6)leaves[7].flags|=VM_USER;
        if(bad==7)++leaves[7].frame;if(bad==8)b.supervised=false;
        if(bad==9)b.location_mapped=false;if(bad==10)b.memory_mapped=false;
        if(bad==11)b.vm_mapped=false;if(bad==12)b.reservation_mapped=true;
        if(bad==13)b.link_mapped_pages=1;if(bad==14)b.rebind_enabled=true;
        if(bad==15)b.inventory_prepared=false;if(bad==16)b.pipe_state_prepared=false;
        if(bad==17)b.engine_mapped_pages=3;
        if(bad==23)leaves[7].flags&=~VM_DEVICE;
        pv=~0U;CHECK(!polaris_mmio_read_pipe_state_held(&ph,pid+(bad==18),bad==19?(Process*)1:&owner,
            bad==20?6:0,(PolarisPipeStateField)(bad==21?7:bad==22?~0U:0),&pv) && !pv && load_calls==42);
        leaves[7]=saved;exited=wrong_context=false;assignment.state=PCI_ASSIGNMENT_ASSIGNED;
        assignment.dma_gate_active=false;load_interrupts=true;b.supervised=b.location_mapped=b.memory_mapped=b.vm_mapped=true;
        b.reservation_mapped=b.rebind_enabled=false;b.link_mapped_pages=0;
        b.inventory_prepared=b.pipe_state_prepared=true;b.engine_mapped_pages=4;
    }
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;CHECK(!polaris_mmio_enable_rebind(&ph,pid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_close(&b) && !polaris_mmio_read_pipe_state_held(&ph,pid,&owner,0,0,&pv));
    CHECK(polaris_mmio_hold_release(&ph,pid));
    fail_unmap=2;CHECK(!polaris_mmio_cleanup(&b) && b.engine_mapped_pages==3);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty() && !store_calls);
    puts("PASS: pipe-state mode;42 independently calculated RO routes;24 context/selector/mode/leaf refusals;eleven existing leaves;held/partial cleanup;no RW promotion or stores.");
    load_calls=0;
    }
    {
    /* Engine observation pages: no engine mutation or completion grant. */
    CHECK(reset());owner.kernel=true;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,(Process*)1,b.identity));
    PolarisMmioHold eh;u64 eid;u32 ev;
    CHECK(polaris_mmio_hold_acquire(&eh,&b,b.identity,&owner,&eid));
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_read_engine_held(&eh,eid,&owner,0,&ev) && !ev && !load_calls);
    CHECK(polaris_mmio_hold_release(&eh,eid));
    CHECK(polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(b.engine_mapped_pages==4 && map_calls==11 && !store_calls);
    CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_acquire(&eh,&b,b.identity,&owner,&eid));
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;CHECK(!polaris_mmio_enable_rebind(&eh,eid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    const u32 offsets[8]={0x8010,0x8008,0x86D8,0x8234,0x3B000,0xE4C,0xD048,0xD848};
    const u32 slots[8]={12,12,12,12,14,11,13,13};
    for(u32 f=0;f<8;++f){
        CHECK(polaris_mmio_read_engine_held(&eh,eid,&owner,f,&ev) && ev==load_value);
        CHECK(load_address==b.virtual_base+(u64)slots[f]*VM_PAGE_SIZE+(offsets[f]&0xFFFU));
    }
    CHECK(!polaris_mmio_read_engine_held(&eh,eid,(Process*)1,0,&ev) && !ev && load_calls==8);
    for(u32 refusal=0;refusal<15;++refusal){
        u32 slot=refusal==6?7U:refusal==7?10U:refusal==8?9U:8U;Leaf saved=leaves[slot];
        if(refusal==0)exited=true;
        if(refusal==1)wrong_context=true;
        if(refusal==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(refusal==3)assignment.dma_gate_active=true;
        if(refusal==4)load_interrupts=false;
        if(refusal>=5 && refusal<=8)leaves[slot].flags|=VM_WRITE;
        if(refusal==11)leaves[slot].frame++;
        if(refusal==12)b.supervised=false;
        if(refusal==13)b.vm_mapped=false;
        if(refusal==14)b.engine_mapped_pages=3;
        u32 field=refusal==6?5U:refusal==7?4U:refusal==8?6U:refusal==10?8U:0U;
        ev=~0U;CHECK(!polaris_mmio_read_engine_held(&eh,eid+(refusal==9),&owner,field,&ev) && !ev && load_calls==8);
        leaves[slot]=saved;exited=wrong_context=false;load_interrupts=true;b.supervised=true;b.vm_mapped=true;b.engine_mapped_pages=4;
        assignment.state=PCI_ASSIGNMENT_ASSIGNED;assignment.dma_gate_active=false;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_hold_release(&eh,eid));
    fail_unmap=2;CHECK(!polaris_mmio_cleanup(&b) && b.engine_mapped_pages==3 && b.vm_mapped && b.memory_mapped && b.location_mapped);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty());
    for(u32 refusal=0;refusal<18;++refusal){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
        if(refusal<4)fail_map=8+refusal;
        if(refusal>=4 && refusal<8){const u32 pages[4]={0,0x8000,0xD000,0x3B000};alias=0x63400000ULL+pages[refusal-4];}
        if(refusal==8)CHECK(physmap_virtual_address(0x63408000ULL,&alias));
        if(refusal==9)alias=b.virtual_base+0xB000;
        if(refusal==10)memory.type=7;
        if(refusal==11)assignment.dma_gate_active=true;
        if(refusal==12)wrong_context=true;
        if(refusal==13)change_engine=true;
        if(refusal==14)b.supervised=false;
        if(refusal==15)supported=false;
        if(refusal==16)b.vm_mapped=false;
        if(refusal==17)exited=true;
        CHECK(!polaris_mmio_prepare_engine(&b,&boot,&owner,b.identity));
        CHECK(!b.engine_mapped_pages || b.closing);
        alias=0;memory.type=11;assignment.dma_gate_active=false;wrong_context=exited=false;supported=true;b.vm_mapped=true;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    puts("PASS: engine four RO/NX/UC pages;eight exact routes;15 held-read refusals;18 preparation boundaries;all map prefixes;checked partial cleanup/no write promotion.");
    load_calls=0;
    }
    {
    /* Optional VM page: exact routes, checked leaves and retained teardown. */
    CHECK(reset());owner.kernel=true;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_vm(&b,&boot,(Process*)1,b.identity));
    PolarisMmioHold rh;u64 rid;u32 rv;
    CHECK(polaris_mmio_hold_acquire(&rh,&b,b.identity,&owner,&rid));
    CHECK(!polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_read_vm_held(&rh,rid,&owner,0,&rv) && !rv && !load_calls);
    CHECK(polaris_mmio_hold_release(&rh,rid));
    CHECK(polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(b.vm_mapped && map_calls==7 && !store_calls);
    CHECK(!polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_acquire(&rh,&b,b.identity,&owner,&rid));
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;
    CHECK(!polaris_mmio_enable_rebind(&rh,rid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    for(u32 f=0;f<25;++f){
        CHECK(polaris_mmio_read_vm_held(&rh,rid,&owner,f,&rv) && rv==load_value);
        u32 offset=0;CHECK(polaris_vm_offset(f,0x40000,&offset));
        CHECK(load_address==b.virtual_base+((offset&~0xFFFU)==POLARIS_VM_PAGE?10ULL:4ULL)*VM_PAGE_SIZE+(offset&0xFFFU));
    }
    for(u32 refusal=0;refusal<11;++refusal){
        u32 slot=refusal==6?4U:6U;Leaf saved=leaves[slot];
        if(refusal==0)exited=true;
        if(refusal==1)wrong_context=true;
        if(refusal==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(refusal==3)assignment.dma_gate_active=true;
        if(refusal==4)load_interrupts=false;
        if(refusal==5 || refusal==6)leaves[slot].flags|=VM_WRITE;
        if(refusal==9)leaves[slot].frame++;
        if(refusal==10)b.supervised=false;
        rv=~0U;CHECK(!polaris_mmio_read_vm_held(&rh,rid+(refusal==7),&owner,
            refusal==8?25:refusal==6?5:0,&rv) && !rv && load_calls==25);
        leaves[slot]=saved;exited=wrong_context=false;load_interrupts=true;b.supervised=true;
        assignment.state=PCI_ASSIGNMENT_ASSIGNED;assignment.dma_gate_active=false;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_hold_release(&rh,rid));
    fail_unmap=1;CHECK(!polaris_mmio_cleanup(&b) && b.vm_mapped && b.memory_mapped && b.location_mapped);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty());
    for(u32 refusal=0;refusal<10;++refusal){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        if(refusal==0)fail_map=7;
        if(refusal==1)alias=0x63401000ULL;
        if(refusal==2)CHECK(physmap_virtual_address(0x63401000ULL,&alias));
        if(refusal==3)alias=b.virtual_base+0xA000;
        if(refusal==4)memory.type=7;
        if(refusal==5)assignment.dma_gate_active=true;
        if(refusal==6)wrong_context=true;
        if(refusal==7)change_vm=true;
        if(refusal==8)b.supervised=false;
        if(refusal==9)supported=false;
        CHECK(!polaris_mmio_prepare_vm(&b,&boot,&owner,b.identity));
        CHECK(!b.vm_mapped || (refusal==7 && b.closing));
        alias=0;memory.type=11;assignment.dma_gate_active=false;wrong_context=false;supported=true;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    puts("PASS: VM configuration page RO/NX/UC;25 fixed routes;11 held-read refusals;10 prepare boundaries;hold/pin/partial teardown retention;no write promotion.");
    load_calls=0;
    }
    /* Optional VGA page: exact routes, checked leaves and retained teardown. */
    CHECK(reset());owner.kernel=true;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,(Process*)1,b.identity));
    PolarisMmioHold rh;u64 rid;u32 rv;
    CHECK(polaris_mmio_hold_acquire(&rh,&b,b.identity,&owner,&rid));
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_read_reservation_held(&rh,rid,&owner,0,&rv) && !rv && !load_calls);
    CHECK(polaris_mmio_hold_release(&rh,rid));
    CHECK(polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(b.reservation_mapped && map_calls==7 && !store_calls);
    CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_hold_acquire(&rh,&b,b.identity,&owner,&rid));
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;
    CHECK(!polaris_mmio_enable_rebind(&rh,rid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    for(u32 f=0;f<2;++f){
        CHECK(polaris_mmio_read_reservation_held(&rh,rid,&owner,f,&rv) && rv==load_value);
        CHECK(load_address==b.virtual_base+(f?0xD74ULL:0x9330ULL));
    }
    for(u32 refusal=0;refusal<11;++refusal){
        u32 slot=refusal==6?0U:6U;Leaf saved=leaves[slot];
        if(refusal==0)exited=true;
        if(refusal==1)wrong_context=true;
        if(refusal==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(refusal==3)assignment.dma_gate_active=true;
        if(refusal==4)load_interrupts=false;
        if(refusal==5 || refusal==6)leaves[slot].flags|=VM_WRITE;
        if(refusal==9)leaves[slot].frame++;
        if(refusal==10)b.supervised=false;
        rv=~0U;CHECK(!polaris_mmio_read_reservation_held(&rh,rid+(refusal==7),&owner,
            refusal==8?2:refusal==6?1:0,&rv) && !rv && load_calls==2);
        leaves[slot]=saved;exited=wrong_context=false;load_interrupts=true;b.supervised=true;
        assignment.state=PCI_ASSIGNMENT_ASSIGNED;assignment.dma_gate_active=false;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_hold_release(&rh,rid));
    fail_unmap=1;CHECK(!polaris_mmio_cleanup(&b) && b.reservation_mapped && b.memory_mapped && b.location_mapped);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty());
    for(u32 refusal=0;refusal<10;++refusal){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        if(refusal==0)fail_map=7;
        if(refusal==1)alias=0x63400000ULL;
        if(refusal==2)CHECK(physmap_virtual_address(0x63400000ULL,&alias));
        if(refusal==3)alias=b.virtual_base+0x9000;
        if(refusal==4)memory.type=7;
        if(refusal==5)assignment.dma_gate_active=true;
        if(refusal==6)wrong_context=true;
        if(refusal==7)change_reservation=true;
        if(refusal==8)b.supervised=false;
        if(refusal==9)supported=false;
        CHECK(!polaris_mmio_prepare_reservation(&b,&boot,&owner,b.identity));
        CHECK(!b.reservation_mapped || (refusal==7 && b.closing));
        alias=0;memory.type=11;assignment.dma_gate_active=false;wrong_context=false;supported=true;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    puts("PASS: VGA reservation page RO/NX/UC;two fixed routes;11 held-read refusals;10 prepare boundaries;hold/pin/partial teardown retention;no write promotion.");
    load_calls=0;
    /* Optional memory diagnostics: exact routes, RO flags and retained teardown. */
    CHECK(reset());owner.kernel=true;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
    CHECK(!polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity+1));
    CHECK(!polaris_mmio_prepare_memory(&b,&boot,(Process*)1,b.identity));
    CHECK(polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(b.memory_mapped && map_calls==6 && !load_calls && !store_calls);
    CHECK(!polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
    CHECK(!polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
    PolarisMmioHold mh;u64 mid;u32 mv;
    CHECK(polaris_mmio_hold_acquire(&mh,&b,b.identity,&owner,&mid));
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;
    CHECK(!polaris_mmio_enable_rebind(&mh,mid));native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    const u32 memory_offsets[4]={0x2024,0x2C04,0x5428,0x2068};
    for(u32 f=0;f<4;++f){
        CHECK(polaris_mmio_read_memory_held(&mh,mid,&owner,(PolarisMemoryField)f,&mv) && mv==load_value);
        CHECK(load_address==b.virtual_base+(f==2?8ULL:4ULL)*VM_PAGE_SIZE+(memory_offsets[f]&0xFFF));
    }
    for(u32 refusal=0;refusal<9;++refusal){
        u32 slot=refusal==6?5U:4U;Leaf saved=leaves[slot];
        if(refusal==0)exited=true;
        if(refusal==1)wrong_context=true;
        if(refusal==2)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if(refusal==3)assignment.dma_gate_active=true;
        if(refusal==4)load_interrupts=false;
        if(refusal==5 || refusal==6)leaves[slot].flags|=VM_WRITE;
        mv=~0U;CHECK(!polaris_mmio_read_memory_held(&mh,mid+(refusal==7),&owner,
            (PolarisMemoryField)(refusal==8?4:refusal==6?2:0),&mv) && !mv && load_calls==4);
        leaves[slot]=saved;exited=wrong_context=false;load_interrupts=true;
        assignment.state=PCI_ASSIGNMENT_ASSIGNED;assignment.dma_gate_active=false;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    CHECK(polaris_mmio_hold_release(&mh,mid));
    fail_unmap=1;CHECK(!polaris_mmio_cleanup(&b) && b.memory_mapped && b.location_mapped && b.active_holds==0);
    fail_unmap=0;CHECK(polaris_mmio_cleanup(&b) && empty());
    for(u32 refusal=0;refusal<8;++refusal){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17));
        CHECK(polaris_mmio_prepare_location(&b,&boot,&owner,b.identity));
        if(refusal==0)fail_map=6;
        if(refusal==1)alias=0x63405000ULL;
        if(refusal==2)memory.type=7;
        if(refusal==3)assignment.dma_gate_active=true;
        if(refusal==4)wrong_context=true;
        if(refusal==5)change_memory=true;
        if(refusal==6)b.supervised=false;
        if(refusal==7)CHECK(polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
        CHECK(!polaris_mmio_prepare_memory(&b,&boot,&owner,b.identity));
        CHECK(!b.memory_mapped || (refusal==5 && b.closing));
        alias=0;memory.type=11;assignment.dma_gate_active=false;wrong_context=false;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    puts("PASS: memory size page RO/NX/UC;four fixed routes;9 held-read refusals;8 prepare boundaries;pin/hold/partial teardown retention;no native write promotion.");
    load_calls=0;
    /* Optional global page retains the same assignment pins and cleanup ledger. */
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    u64 location_binding_id = polaris_mmio_binding_identity(&b), location_hold_id = 0;
    PolarisMmioHold location_hold;
    u32 location_value = ~0U;
    CHECK(!polaris_mmio_prepare_location(&b, &boot, &owner, location_binding_id+1));
    CHECK(!polaris_mmio_prepare_location(&b, &boot, (Process *)1, location_binding_id));
    CHECK(polaris_mmio_hold_acquire(&location_hold, &b, location_binding_id, &owner, &location_hold_id));
    CHECK(!polaris_mmio_prepare_location(&b, &boot, &owner, location_binding_id));
    CHECK(!polaris_mmio_read_location_held(&location_hold, location_hold_id, &owner,
        POLARIS_LOCATION_MC_FB, &location_value) && !location_value && !load_calls);
    CHECK(polaris_mmio_hold_release(&location_hold, location_hold_id));
    CHECK(polaris_mmio_prepare_location(&b, &boot, &owner, location_binding_id));
    CHECK(b.location_mapped && map_calls==5 && b.mapped_pages==4 &&
        assignment.active_access_count==1 && assignment.child_resource_count==1);
    CHECK(!polaris_mmio_prepare_location(&b, &boot, &owner, location_binding_id));
    CHECK(polaris_mmio_hold_acquire(&location_hold, &b, location_binding_id, &owner, &location_hold_id));
    for (unsigned field=0; field<2; ++field) {
        CHECK(polaris_mmio_read_location_held(&location_hold, location_hold_id, &owner,
            (PolarisLocationRegister)field, &location_value) && location_value==0x12345678U &&
            load_address==b.virtual_base+0x4000ULL+(field ? 0xC04ULL : 0x24ULL));
    }
    CHECK(load_calls==2);
    for (unsigned refusal=0; refusal<9; ++refusal) {
        if (refusal==0) load_interrupts=false;
        if (refusal==1) wrong_context=true;
        if (refusal==2) exited=true;
        if (refusal==3) assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        if (refusal==4) assignment.dma_gate_active=true;
        if (refusal==5) leaves[4].flags=VM_DEVICE|VM_USER;
        if (refusal==6) leaves[4].frame++;
        CHECK(!polaris_mmio_read_location_held(&location_hold, location_hold_id+(refusal==7),
            &owner, (PolarisLocationRegister)(refusal==8 ? 2 : 0), &location_value) &&
            !location_value && load_calls==2);
        load_interrupts=true; wrong_context=exited=false; assignment.state=PCI_ASSIGNMENT_ASSIGNED;
        assignment.dma_gate_active=false; leaves[4].flags=VM_DEVICE;
        if (refusal==6) leaves[4].frame--;
    }
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls && b.location_mapped);
    CHECK(polaris_mmio_hold_release(&location_hold, location_hold_id));
    fail_unmap=1;
    CHECK(!polaris_mmio_cleanup(&b) && b.location_mapped && b.mapped_pages==4);
    fail_unmap=0;
    CHECK(polaris_mmio_cleanup(&b) && empty() && unmap_calls==6);
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b,&boot,&assignment,&owner,17U));
    change_location=true;
    CHECK(!polaris_mmio_prepare_location(&b,&boot,&owner,polaris_mmio_binding_identity(&b)) &&
        b.location_mapped && b.closing && !polaris_mmio_binding_prepared(&b));
    CHECK(polaris_mmio_cleanup(&b) && empty());
    load_calls=0;
    for (unsigned refusal=0; refusal<7; ++refusal) {
        CHECK(reset());
        CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
        location_binding_id=polaris_mmio_binding_identity(&b);
        if (refusal==0) fail_map=5;
        if (refusal==1) alias=b.plan.bar.base+0x2000;
        if (refusal==2) {
            CHECK(physmap_virtual_address(b.plan.bar.base+0x2000,&alias));
        }
        if (refusal==3) alias=b.virtual_base+0x4000;
        if (refusal==4) memory.type=7;
        if (refusal==5) config[4]=0;
        if (refusal==6) wrong_context=true;
        CHECK(!polaris_mmio_prepare_location(&b,&boot,&owner,location_binding_id) && !b.location_mapped);
        alias=0; memory.type=11; wrong_context=false;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b,&boot,&assignment,&owner,17U));
    PolarisMmioHold witness_hold;
    u64 witness_hold_id=0;
    CHECK(polaris_mmio_hold_acquire(&witness_hold,&b,polaris_mmio_binding_identity(&b),&owner,&witness_hold_id));
    const u32 witness_offset[6][3]={
        {0x6844,0x6848,0x6E98},{0x7044,0x7048,0x7698},{0x7844,0x7848,0x7E98},
        {0x10044,0x10048,0x10698},{0x10844,0x10848,0x10E98},{0x11044,0x11048,0x11698}};
    u32 witness_value=~0U;
    for (u32 pipe=0;pipe<6;++pipe) for (u32 field=0;field<3;++field) {
        u32 offset=0;
        CHECK(jcos_polaris_witness_offset(pipe,(PolarisPlaneWitnessRegister)field,0x40000,&offset) &&
            offset==witness_offset[pipe][field]);
        CHECK(!jcos_polaris_witness_offset(pipe,(PolarisPlaneWitnessRegister)field,offset+3ULL,&offset) &&
            !offset);
        u32 slot=0;
        while (slot<b.plan.page_count && b.plan.page_offsets[slot]!=(witness_offset[pipe][field]&~0xFFFU)) ++slot;
        CHECK(polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,pipe,
            (PolarisPlaneWitnessRegister)field,&witness_value) && witness_value==0x12345678U &&
            load_address==b.virtual_base+(u64)slot*VM_PAGE_SIZE+(witness_offset[pipe][field]&0xFFFU));
    }
    CHECK(load_calls==18);
    CHECK(!polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,6,
        POLARIS_WITNESS_UPDATE,&witness_value) && !witness_value && load_calls==18);
    CHECK(!polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,0,
        (PolarisPlaneWitnessRegister)~0U,&witness_value) && !witness_value && load_calls==18);
    load_interrupts=false;
    CHECK(!polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,0,
        POLARIS_WITNESS_UPDATE,&witness_value) && !witness_value && load_calls==18);
    load_interrupts=true; leaves[0].flags=VM_DEVICE|VM_WRITE;
    CHECK(!polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,0,
        POLARIS_WITNESS_UPDATE,&witness_value) && !witness_value && load_calls==18);
    leaves[0].flags=VM_DEVICE;
    CHECK(polaris_mmio_close(&b));
    CHECK(!polaris_mmio_read_witness_held(&witness_hold,witness_hold_id,&owner,0,
        POLARIS_WITNESS_UPDATE,&witness_value) && !witness_value && load_calls==18);
    CHECK(polaris_mmio_hold_release(&witness_hold,witness_hold_id) && polaris_mmio_cleanup(&b) && empty());
    load_calls=0;
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    CHECK(polaris_mmio_binding_prepared(&b) && map_calls == 4U &&
        assignment.child_resource_count == 1U && assignment.active_access_count == 1U);
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    CHECK(!polaris_mmio_prepare(&duplicate, &boot, &assignment, &owner, 17U));
    CHECK(polaris_mmio_cleanup(&b) && empty());
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    u64 binding_id = polaris_mmio_binding_identity(&b), hold_id = 0;
    PolarisMmioHold hold, copied_hold, replacement_hold;
    CHECK(binding_id && !polaris_mmio_binding_identity((void *)1));
    CHECK(!polaris_mmio_hold_release((void *)1, 1ULL));
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id + 1ULL, &owner, &hold_id) && !hold_id);
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id, (Process *)1, &hold_id) && !hold_id);
    CHECK(polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &hold_id) &&
        hold_id && b.active_holds == 1U && polaris_mmio_hold_count() == 1U);
    u32 value = ~0U;
    for (u32 pipe = 0; pipe < POLARIS_DISPLAY_PIPE_COUNT; ++pipe) {
        for (u32 field = 0; field < POLARIS_DISPLAY_REGISTER_COUNT; ++field) {
            u32 offset = 0;
            CHECK(jcos_polaris_register_offset(pipe, (PolarisDisplayRegister)field, b.plan.bar.size, &offset));
            u32 page = 0;
            while (page < b.plan.page_count && b.plan.page_offsets[page] != (offset & ~0xFFFU)) ++page;
            CHECK(polaris_mmio_read_held(&hold, hold_id, &owner, pipe, (PolarisDisplayRegister)field, &value) &&
                value == 0x12345678U && load_address == b.virtual_base + (u64)page * VM_PAGE_SIZE + (offset & 0xFFFU));
        }
    }
    CHECK(load_calls == 90U);
    for (u32 refusal = 0; refusal < 8U; ++refusal) {
        if (refusal == 0) load_interrupts = false;
        if (refusal == 1) wrong_context = true;
        if (refusal == 2) exited = true;
        if (refusal == 3) assignment.state = PCI_ASSIGNMENT_QUARANTINED;
        if (refusal == 4) assignment.dma_gate_active = true;
        if (refusal == 5) leaves[0].flags = VM_DEVICE | VM_WRITE;
        if (refusal == 6) leaves[0].frame++;
        value = ~0U;
        CHECK(!polaris_mmio_read_held(&hold, hold_id + (refusal == 7), &owner, 0U,
            POLARIS_REG_CRTC_CONTROL, &value) && !value && load_calls == 90U);
        load_interrupts = true; wrong_context = exited = false;
        assignment.state = PCI_ASSIGNMENT_ASSIGNED; assignment.dma_gate_active = false;
        leaves[0].flags = VM_DEVICE;
        if (refusal == 6) leaves[0].frame--;
    }
    CHECK(!polaris_mmio_read_held(&hold, hold_id, &owner, 6U, POLARIS_REG_CRTC_CONTROL, &value));
    CHECK(!polaris_mmio_read_held(&hold, hold_id, &owner, 0U, POLARIS_DISPLAY_REGISTER_COUNT, &value));
    CHECK(!polaris_mmio_read_held((void *)1, hold_id, &owner, 0U, POLARIS_REG_CRTC_CONTROL, &value));
    CHECK(load_calls == 90U);
    copied_hold = hold;
    CHECK(!polaris_mmio_hold_release(&copied_hold, hold_id));
    u64 rejected_id = ~0ULL;
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &rejected_id) && !rejected_id);
    CHECK(!polaris_mmio_cleanup(&b) && b.closing && b.mapped_pages == 4U && !unmap_calls &&
        assignment.active_access_count == 1U && assignment.child_resource_count == 1U);
    CHECK(!polaris_mmio_hold_acquire(&replacement_hold, &b, binding_id, &owner, &rejected_id) && !rejected_id);
    exited = true; assignment.state = PCI_ASSIGNMENT_QUARANTINED;
    CHECK(!polaris_mmio_hold_release(&hold, hold_id + 1ULL));
    CHECK(polaris_mmio_hold_release(&hold, hold_id) && !b.active_holds &&
        !polaris_mmio_hold_release(&hold, hold_id));
    CHECK(polaris_mmio_cleanup(&b) && empty());
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    CHECK(polaris_mmio_binding_identity(&b) != binding_id);
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &rejected_id));
    binding_id = polaris_mmio_binding_identity(&b);
    u64 new_hold_id = 0;
    CHECK(polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &new_hold_id) && new_hold_id != hold_id);
    CHECK(!polaris_mmio_hold_release(&hold, hold_id) && b.active_holds == 1U);
    CHECK(polaris_mmio_hold_release(&hold, new_hold_id));
    CHECK(polaris_mmio_close(&b) && !polaris_mmio_binding_prepared(&b));
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &rejected_id));
    CHECK(polaris_mmio_cleanup(&b) && empty());
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    binding_id = polaris_mmio_binding_identity(&b);
    PolarisMmioHold held[POLARIS_MMIO_HOLD_CAPACITY];
    u64 held_ids[POLARIS_MMIO_HOLD_CAPACITY];
    for (u32 i = 0; i < POLARIS_MMIO_HOLD_CAPACITY; ++i)
        CHECK(polaris_mmio_hold_acquire(&held[i], &b, binding_id, &owner, &held_ids[i]));
    CHECK(!polaris_mmio_hold_acquire(&hold, &b, binding_id, &owner, &rejected_id) && !rejected_id &&
        polaris_mmio_hold_count() == POLARIS_MMIO_HOLD_CAPACITY);
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    for (u32 i = 0; i < POLARIS_MMIO_HOLD_CAPACITY; ++i)
        CHECK(polaris_mmio_hold_release(&held[i], held_ids[i]));
    CHECK(polaris_mmio_cleanup(&b) && empty());
    for (u32 failure = 1U; failure <= 4U; ++failure) {
        CHECK(reset()); fail_map = failure;
        CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
        CHECK(map_calls == failure && unmap_calls == failure - 1U && empty());
    }
    CHECK(reset()); fail_map = 4U; fail_unmap = 2U;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    CHECK(polaris_mmio_binding_valid(&b) && !polaris_mmio_binding_prepared(&b) &&
        b.mapped_pages == 2U && assignment.active_access_count == 1U && assignment.child_resource_count == 1U);
    fail_unmap = 0; exited = true; assignment.state = PCI_ASSIGNMENT_QUARANTINED;
    CHECK(polaris_mmio_cleanup(&b) && empty());
    CHECK(reset()); change_after_map = true;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty());
    for (u32 stage = 0; stage < 2U; ++stage) {
        CHECK(reset()); fail_child = stage == 0; fail_access = stage == 1;
        CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() && !map_calls);
    }
    for (u32 stage = 0; stage < 2U; ++stage) {
        CHECK(reset());
        CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
        fail_access_release = stage == 0; fail_child_release = stage == 1;
        CHECK(!polaris_mmio_cleanup(&b) && polaris_mmio_binding_valid(&b) && !b.mapped_pages);
        CHECK(assignment.child_resource_count == 1U && assignment.active_access_count == (stage == 0 ? 1U : 0U));
        fail_access_release = fail_child_release = false;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    for (u32 failure = 1U; failure <= 4U; ++failure) {
        CHECK(reset());
        CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
        fail_unmap = failure;
        CHECK(!polaris_mmio_cleanup(&b) && b.mapped_pages == 5U - failure &&
            assignment.active_access_count == 1U && assignment.child_resource_count == 1U);
        fail_unmap = 0;
        CHECK(polaris_mmio_cleanup(&b) && empty());
    }
    CHECK(reset());
    CHECK(polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U));
    assignment.resource.id++;
    CHECK(!polaris_mmio_binding_prepared(&b) && !polaris_mmio_cleanup(&b) && !unmap_calls);
    assignment.resource.id--;
    wrong_context = true;
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    wrong_context = false;
    leaves[3].flags = VM_DEVICE | VM_WRITE;
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    leaves[3].flags = VM_DEVICE; leaves[3].frame++;
    CHECK(!polaris_mmio_cleanup(&b) && !unmap_calls);
    leaves[3].frame--;
    CHECK(polaris_mmio_cleanup(&b) && empty());
    for (u32 which = 0; which < 4U; ++which) {
        CHECK(reset());
        if (which == 0) alias = 0x63406000ULL;
        if (which == 1) alias = PHYS_MAP_BASE + 0x63406000ULL;
        if (which == 2) alias = POLARIS_MMIO_WINDOW_BASE;
        if (which == 3) memory.type = 7U; /* Firmware RAM conflict. */
        CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() && !map_calls);
    }
    CHECK(reset()); supported = false;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && !config_reads && empty());
    CHECK(reset()); config[4] |= PCI_COMMAND_BUS_MASTER; fail_map = 2U;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty());
    CHECK(assignment.bus_master_exposed); /* Cleanup cannot clear observed DMA history. */
    CHECK(reset()); config[4] |= PCI_COMMAND_BUS_MASTER;
    boot.framebuffer_bar_queries[3].prefix[3] = 0x41U;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() &&
        assignment.bus_master_exposed && !map_calls);
    CHECK(reset()); config[4] |= PCI_COMMAND_BUS_MASTER; config[0x50] = 0xFFU;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() &&
        assignment.bus_master_exposed && !map_calls);
    CHECK(reset()); config[0x52] = 0U;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() && !map_calls);
    CHECK(reset()); assignment.dma_gate_active = true;
    CHECK(!polaris_mmio_prepare(&b, &boot, &assignment, &owner, 17U) && empty() && !config_reads);
    for(u32 n=0;n<3;++n){
        CHECK(reset());owner.kernel=true;
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17U) && polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
        const PolarisHardwareProfile *p=b.plan.profile;PolarisHardwareProfile copy=*p;
        b.plan.profile=n==0?0:n==1?(const PolarisHardwareProfile*)1:&copy;
        u32 unmaps=unmap_calls;CHECK(!polaris_mmio_cleanup(&b) && unmaps==unmap_calls && b.child_pinned && b.access_pinned && b.closing);
        b.plan.profile=p;CHECK(polaris_mmio_cleanup(&b)&&empty());
    }
    CHECK(reset());owner.kernel=true;config[4]|=PCI_COMMAND_BUS_MASTER;
    CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17U));
    CHECK(polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
    PolarisMmioHold native_hold={0};u64 native_id=0;
    CHECK(polaris_mmio_hold_acquire(&native_hold,&b,b.identity,&owner,&native_id));
    const PolarisHardwareProfile *saved_profile=b.plan.profile;
    CHECK(saved_profile==polaris_profile_qualified());PolarisHardwareProfile copied_profile=*saved_profile;
    const PolarisHardwareProfile *bad_profile[3]={0,(const PolarisHardwareProfile*)1,&copied_profile};
    for(u32 n=0;n<3;++n){
        b.plan.profile=bad_profile[n];u32 value=~0U,loads=load_calls,stores=store_calls,maps=map_calls,unmaps=unmap_calls;
        CHECK(!polaris_mmio_binding_prepared(&b) && !polaris_mmio_read_stream_held(&native_hold,native_id,&owner,0,&value) && !value);
        CHECK(!polaris_mmio_enable_rebind(&native_hold,native_id) && !polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
        CHECK(!polaris_mmio_hold_release(&native_hold,native_id) );
        CHECK(loads==load_calls && stores==store_calls && maps==map_calls && unmaps==unmap_calls && b.active_holds==1 && b.child_pinned && b.access_pinned);
        b.plan.profile=saved_profile;CHECK(polaris_mmio_binding_prepared(&b));
    }
    puts("PASS: forged/null/unmapped MMIO profile refused before IO; ambiguous holds/mappings/pins retained; canonical profile restored.");
    const u32 stream_offsets[5]={0x6290,0x6294,0x6000,0xEF4,0xEF8};
    for(u32 f=0;f<5;++f){u32 v=0;CHECK(polaris_mmio_read_stream_held(&native_hold,native_id,&owner,f,&v)&&v==0x12345678&&load_address==b.virtual_base+stream_offsets[f]);}
    u32 stream_leaf=0;while(stream_leaf<16 && leaves[stream_leaf].address!=b.virtual_base+0x6000)++stream_leaf;CHECK(stream_leaf<16);
    for(u32 bad=0;bad<7;++bad){
        u32 before=load_calls,v=~0U;
        if(bad==1)wrong_context=true;
        if(bad==2)leaves[stream_leaf].flags|=VM_WRITE;
        if(bad==3)++leaves[stream_leaf].frame;
        if(bad==4)load_interrupts=false;
        if(bad==5)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        CHECK(!polaris_mmio_read_stream_held(&native_hold,native_id+(bad==0),&owner,bad==6?5:0,&v)&&!v&&load_calls==before);
        if(bad==1)wrong_context=false;
        if(bad==2)leaves[stream_leaf].flags=VM_DEVICE;
        if(bad==3)--leaves[stream_leaf].frame;
        if(bad==4)load_interrupts=true;
        if(bad==5)assignment.state=PCI_ASSIGNMENT_ASSIGNED;
    }
    CHECK(!polaris_mmio_enable_rebind(&native_hold,native_id) && !store_calls);
    native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;native_lease=DISPLAY_LEASE_USER;
    CHECK(!polaris_mmio_enable_rebind(&native_hold,native_id));
    native_lease=DISPLAY_LEASE_KERNEL;
    CHECK(polaris_mmio_enable_rebind(&native_hold,native_id));
    CHECK(!polaris_mmio_enable_rebind(&native_hold,native_id));
    u32 stream_denied=~0U;CHECK(!polaris_mmio_read_stream_held(&native_hold,native_id,&owner,0,&stream_denied)&&!stream_denied);
    CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0));
    CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF5));
    CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4) &&
        store_calls==1 && stored_value==0xF4 && stored_address==b.virtual_base+0x81C);
    CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0) &&
        store_calls==2 && stored_address==b.virtual_base+0x810);
    CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
    assignment.state=PCI_ASSIGNMENT_QUARANTINED;
    u32 native_value=~0U;
    CHECK(!polaris_mmio_read_held(&native_hold,native_id,&owner,0,POLARIS_REG_PRIMARY_HIGH,&native_value));
    CHECK(polaris_mmio_rebind_read(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,&native_value));
    native_lease=DISPLAY_LEASE_USER;CHECK(!polaris_mmio_arm_recovery(&native_hold,native_id));
    native_lease=DISPLAY_LEASE_KERNEL;CHECK(polaris_mmio_arm_recovery(&native_hold,native_id));
    CHECK(!polaris_mmio_arm_recovery(&native_hold,native_id));
    CHECK(!polaris_mmio_rebind_write(&native_hold,native_id+1,POLARIS_REG_PRIMARY_HIGH,0xF4));
    load_interrupts=false;CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
    load_interrupts=true;
    CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
    CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0) && store_calls==4);
    CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0));
    CHECK(!polaris_mmio_cleanup(&b));
    CHECK(polaris_mmio_hold_release(&native_hold,native_id) && polaris_mmio_cleanup(&b) &&
        assignment.state==PCI_ASSIGNMENT_QUARANTINED && assignment.bus_master_exposed);
    for(u32 prefix=0;prefix<=3;++prefix){
        CHECK(reset());owner.kernel=true;native_lease=DISPLAY_LEASE_KERNEL;
        native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;store_calls=0;
        u32 snapshot[86];polaris_vtotal_actual_fixture(snapshot);
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17U));
        CHECK(polaris_mmio_hold_acquire(&native_hold,&b,b.identity,&owner,&native_id));
        CHECK(!polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));
        native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;
        CHECK(polaris_mmio_enable_rebind(&native_hold,native_id));
        CHECK(!polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0));
        snapshot[80]=1;CHECK(!polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));snapshot[80]=0;
        CHECK(polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));
        CHECK(!polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));
        CHECK(!b.dp_stream_valid&&!polaris_mmio_dp_write(&native_hold,native_id,0,0x10200));
        for(u32 bad=0;bad<9;++bad){
            if(bad==0)wrong_context=true;
            if(bad==1)native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
            if(bad==2)native_lease=DISPLAY_LEASE_USER;
            if(bad==3)assignment.dma_gate_active=true;
            if(bad==4)leaves[0].flags|=VM_USER;
            if(bad==5)leaves[0].flags=VM_DEVICE;
            if(bad==6)++leaves[0].frame;
            if(bad==7)assignment.state=PCI_ASSIGNMENT_QUARANTINED;
            if(bad==8)load_interrupts=false;
            CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,0,1132)&&store_calls==2&&!b.vtotal_next);
            wrong_context=false;native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;native_lease=DISPLAY_LEASE_KERNEL;
            assignment.dma_gate_active=false;leaves[0].flags=VM_DEVICE|VM_WRITE;
            if(bad==6)--leaves[0].frame;assignment.state=PCI_ASSIGNMENT_ASSIGNED;load_interrupts=true;
        }
        const u32 offset[6]={0xE20,0xE24,0xE28,0xE70,0xE1C,0xE98};
        for(u32 f=0;f<6;++f){u32 value=0;CHECK(polaris_mmio_vtotal_read(&native_hold,native_id,f,&value)&&value==0x12345678&&load_address==b.virtual_base+offset[f]);}
        u32 value=1,loads_before=load_calls;
        CHECK(!polaris_mmio_vtotal_read(&native_hold,native_id,6,&value)&&!value&&loads_before==load_calls);
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,1,1132));
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id+1,0,1132));
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,0,1133));
        watched_ledger=&b.vtotal_next;
        for(u32 n=0;n<prefix;++n){expected_ledger=n+1;CHECK(polaris_mmio_vtotal_write(&native_hold,native_id,n,n<2?1132:0x11)&&stored_address==b.virtual_base+offset[n]&&b.vtotal_next==n+1);}
        CHECK(store_calls==2+prefix&&!ledger_violation);watched_ledger=0;
        assignment.state=PCI_ASSIGNMENT_QUARANTINED;
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,0,1132));
        CHECK(polaris_mmio_arm_recovery(&native_hold,native_id)&&!b.vtotal_next);
        CHECK(!polaris_mmio_arm_recovery(&native_hold,native_id));
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,0,0));
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,2,0x11));
        watched_ledger=&b.vtotal_next;
        for(u32 n=0;n<3;++n){
            CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
            u32 f=(n+2)%3;expected_ledger=n+1;
            CHECK(polaris_mmio_vtotal_write(&native_hold,native_id,f,0)&&!stored_value&&stored_address==b.virtual_base+offset[f]);
        }
        watched_ledger=0;CHECK(!ledger_violation&&store_calls==5+prefix);
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,1,0));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0)&&store_calls==7+prefix);
        CHECK(!polaris_mmio_vtotal_write(&native_hold,native_id,2,0));
        CHECK(polaris_mmio_close(&b)&&!polaris_mmio_vtotal_write(&native_hold,native_id,2,0));
        CHECK(polaris_mmio_hold_release(&native_hold,native_id)&&polaris_mmio_cleanup(&b)&&empty());
    }
    puts("PASS: production vertical MMIO boundary;all4 primary prefixes;9 stale/context/lease/leaf/IRQ refusals;6 read routes;fixed values/order/no replay;restore before plane;ledger published before store;no GPU access.");
    for(u32 prefix=0;prefix<=5;++prefix){
        CHECK(reset());owner.kernel=true;native_lease=DISPLAY_LEASE_KERNEL;native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;store_calls=0;
        u32 snapshot[96];polaris_vtotal_actual_fixture(snapshot);const u32 tail[5]={0x10201,0,0x1000000,0,2};
        for(u32 n=0;n<10;++n)snapshot[86+n]=tail[n%5];
        CHECK(polaris_mmio_prepare_supervised(&b,&boot,&assignment,17U)&&polaris_mmio_prepare_links(&b,&boot,&owner,b.identity));
        CHECK(polaris_mmio_hold_acquire(&native_hold,&b,b.identity,&owner,&native_id));
        CHECK(!polaris_mmio_enable_dp(&native_hold,native_id,snapshot));native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;
        CHECK(polaris_mmio_enable_rebind(&native_hold,native_id));CHECK(!polaris_mmio_enable_dp(&native_hold,native_id,snapshot));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4)&&polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0));
        snapshot[86]^=1;CHECK(!polaris_mmio_enable_dp(&native_hold,native_id,snapshot));snapshot[86]^=1;
        CHECK(polaris_mmio_enable_dp(&native_hold,native_id,snapshot)&&!polaris_mmio_enable_dp(&native_hold,native_id,snapshot));
        CHECK(!polaris_mmio_enable_vtotal(&native_hold,native_id,snapshot));
        u32 leaf=0;while(leaf<16&&leaves[leaf].address!=b.virtual_base+0x6000)++leaf;CHECK(leaf<16);
        CHECK(leaves[leaf].flags==(VM_DEVICE|VM_WRITE));
        const u32 fields[5]={0,1,2,1,0},values[5]={0x10200,1,0x1000400,0,0x201};
        const u32 offsets[7]={0x6290,0x6294,0x6000,0xEF4,0xEF8,0xE70,0xE98};
        for(u32 f=0;f<7;++f){u32 v=0;CHECK(polaris_mmio_dp_read(&native_hold,native_id,f,&v)&&v==0x12345678&&load_address==b.virtual_base+offsets[f]);}
        CHECK(!b.dp_stream_valid&&!polaris_mmio_dp_write(&native_hold,native_id,0,0x10200));
        for(u32 bad=0;bad<9;++bad){
            if(bad==0)wrong_context=true;if(bad==1)native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
            if(bad==2)native_lease=DISPLAY_LEASE_USER;if(bad==3)assignment.dma_gate_active=true;
            if(bad==4)leaves[leaf].flags|=VM_USER;if(bad==5)leaves[leaf].flags=VM_DEVICE;
            if(bad==6)++leaves[leaf].frame;if(bad==7)assignment.state=PCI_ASSIGNMENT_QUARANTINED;if(bad==8)load_interrupts=false;
            CHECK(!polaris_mmio_dp_write(&native_hold,native_id,0,0x10200)&&store_calls==2&&!b.dp_next);
            wrong_context=false;native_scanout=FRAMEBUFFER_SCANOUT_RETIRED;native_lease=DISPLAY_LEASE_KERNEL;assignment.dma_gate_active=false;
            leaves[leaf].flags=VM_DEVICE|VM_WRITE;if(bad==6)--leaves[leaf].frame;assignment.state=PCI_ASSIGNMENT_ASSIGNED;load_interrupts=true;
        }
        CHECK(!polaris_mmio_dp_write(&native_hold,native_id,1,1)&&!polaris_mmio_dp_write(&native_hold,native_id,0,0x20001));
        watched_ledger=&b.dp_next;
        for(u32 n=0;n<prefix;++n){
            u32 payload=values[n];
            if(!fields[n]){u32 word=0;load_value=n?0x100200:0x10201;CHECK(polaris_mmio_dp_read(&native_hold,native_id,0,&word));payload=n?word|1U:word&~1U;
                CHECK(!polaris_mmio_dp_write(&native_hold,native_id,0,payload^0x100000U));}
            expected_ledger=n+1;CHECK(polaris_mmio_dp_write(&native_hold,native_id,fields[n],payload)&&stored_address==b.virtual_base+offsets[fields[n]]);
        }
        watched_ledger=0;CHECK(!ledger_violation&&store_calls==2+prefix);
        assignment.state=PCI_ASSIGNMENT_QUARANTINED;CHECK(polaris_mmio_arm_recovery(&native_hold,native_id)&&!b.dp_next&&!b.dp_stream_valid);
        CHECK(!polaris_mmio_arm_recovery(&native_hold,native_id));
        watched_ledger=&b.dp_next;
        for(u32 n=0;n<5;++n){
            CHECK(!polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4));
            u32 payload=values[n];
            if(!fields[n]){u32 word=0;load_value=0x100200;CHECK(polaris_mmio_dp_read(&native_hold,native_id,0,&word));payload=n?word|1U:word&~1U;
                CHECK(!polaris_mmio_dp_write(&native_hold,native_id,0,payload^0x100000U));}
            expected_ledger=n+1;CHECK(polaris_mmio_dp_write(&native_hold,native_id,fields[n],payload)&&stored_address==b.virtual_base+offsets[fields[n]]);
        }
        watched_ledger=0;CHECK(!ledger_violation&&!polaris_mmio_dp_write(&native_hold,native_id,0,0x201));
        CHECK(polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_HIGH,0xF4)&&polaris_mmio_rebind_write(&native_hold,native_id,POLARIS_REG_PRIMARY_LOW,0));
        load_value=0x12345678U;
        CHECK(store_calls==9+prefix&&polaris_mmio_close(&b)&&!polaris_mmio_dp_write(&native_hold,native_id,0,0x201));
        CHECK(polaris_mmio_hold_release(&native_hold,native_id)&&polaris_mmio_cleanup(&b)&&empty());
    }
    puts("PASS: DP observed keepout RMW/stale/forged word refusals;exact RW DIG2 leaf;seven semantic routes;all6 primary prefixes;9 stale/context/lease/PTE/IRQ refusals;five fixed payload/order stores;independent recovery before plane;consume-before-store;no replay;mixed vertical refused;RW cleanup/pins;RAM only.");
    native_scanout=FRAMEBUFFER_SCANOUT_FIRMWARE;
    puts("PASS: retired-only supervisor RW leaf; exact HIGH/LOW payload/order; one existing-pin recovery round under retained quarantine; no assignment reuse or hardware.");
    puts("PASS: complete BAR5/D0 plan; all map-failure boundaries; retained rollback/release pins;"
         " owner fault/quarantine; stale identity/context/leaf; alias/RAM refusal; inherited DMA history; bounded holds/close/drain/incarnation; guarded semantic load routes and refusals.");
    return 0;
}
