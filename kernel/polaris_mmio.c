#include "polaris_mmio.h"
_Static_assert(POLARIS_MMIO_PAGE_COUNT+4U+POLARIS_LINK_PAGES+POLARIS_ENGINE_PAGES<=POLARIS_MMIO_WINDOW_STRIDE/VM_PAGE_SIZE,"Diagnostic leaves fit the retained window");
#include "polaris_stream_protocol.h"
#include "address_space.h"
#include "amd_polaris_registers.h"
#include "arch.h"
#include "boot_display.h"
#include "interrupts.h"
#include "lib.h"
#include "object_storage.h"
#include "physmap.h"
#include "device_mmio.h"
#include "framebuffer.h"
#include "display.h"

static void *g_bindings[POLARIS_MMIO_BINDING_CAPACITY];
static void *g_holds[POLARIS_MMIO_HOLD_CAPACITY];
static u64 g_next_binding_identity = 1ULL;
static u64 g_next_hold_identity = 1ULL;
static u64 irq_save(void) {
    u64 flags;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags) : : "memory");
    interrupts_disable();
    return flags;
}
static void irq_restore(u64 flags) { if (flags & (1ULL << 9)) interrupts_enable(); }
static bool same_bytes(const void *a, const void *b, u32 size) {
    const u8 *x = a, *y = b;
    for (u32 i = 0; i < size; ++i) if (x[i] != y[i]) return false;
    return true;
}
bool polaris_mmio_plan(const BootInfo *boot, const PciDevice *device,
    const DisplayProbeInfo *info, u16 pmcsr, PolarisMmioPlan *out) {
    if (!out) return false;
    k_memset(out, 0, sizeof(*out));
    BootDisplayBar bar;
    const PolarisHardwareProfile *profile=polaris_profile_detect(device,info);
    if (!profile || device->subclass || device->prog_if ||
        (device->header_type & 0x7FU) ||
        !info->polaris10_candidate || !(info->command & PCI_COMMAND_MEMORY_SPACE) ||
        info->pm_offset < 0x40U || (info->pm_offset & 3U) || info->pm_offset > 0xF8U ||
        !(info->status & (1U << 4)) || pmcsr == 0xFFFFU || (pmcsr & 3U) ||
        info->bars[profile->access.mmio_bar].index != profile->access.mmio_bar || info->bars[profile->access.mmio_bar].type != PCI_BAR_MMIO32 || info->bars[profile->access.mmio_bar].prefetchable ||
        !display_probe_firmware_bar(boot, device, info, profile->access.mmio_bar, &bar) ||
        bar.size != profile->access.mmio_bytes || (bar.base & (VM_PAGE_SIZE - 1ULL))) return false;
    bool pm_found = false;
    if (info->capability_count > DISPLAY_PROBE_CAPACITY) return false;
    for (u32 i = 0; i < info->capability_count; ++i)
        if (info->capability_offsets[i] == info->pm_offset && info->capability_ids[i] == 1U)
            pm_found = true;
    if (!pm_found) return false;
    const BootDisplayBarQuery *query = &boot->framebuffer_bar_queries[boot->framebuffer_bar_query_index[profile->access.mmio_bar]];
    const BootDisplayBarAudit *audit = &boot->framebuffer_bar_audit[profile->access.mmio_bar];
    BootDisplayBar decoded;
    BootDisplayBarAudit decoded_audit;
    /* A truncated prefix or multi-descriptor audit is sufficient for inventory,
     * never for this first authority-bearing binding. Reparse the entire list. */
    if (query->prefix_size != 48U || query->audit.query_status || audit->query_status ||
        !boot_display_decode_bar_audited(query->prefix, query->prefix_size,
            (u32)bar.base, 0U, profile->access.mmio_bar, &decoded, &decoded_audit) ||
        !same_bytes(&decoded, &bar, sizeof(bar)) ||
        !same_bytes(&decoded_audit, &query->audit, sizeof(decoded_audit)) ||
        !same_bytes(&decoded_audit, audit, sizeof(decoded_audit))) return false;
    PolarisMmioPlan plan;
    k_memset(&plan, 0, sizeof(plan));
    plan.profile=profile;
    plan.bar = bar;
    plan.command = info->command;
    plan.pmcsr = pmcsr;
    plan.pm_offset = info->pm_offset;
    for (u32 pipe = 0; pipe < POLARIS_DISPLAY_PIPE_COUNT; ++pipe) {
        for (u32 field = 0; field < POLARIS_DISPLAY_REGISTER_COUNT; ++field) {
            u32 offset = 0;
            if (!jcos_polaris_register_offset(pipe, (PolarisDisplayRegister)field, bar.size, &offset))
                return false;
            u32 page = offset & ~(u32)(VM_PAGE_SIZE - 1ULL);
            u32 i = 0;
            while (i < plan.page_count && plan.page_offsets[i] != page) ++i;
            if (i < plan.page_count) continue;
            if (plan.page_count == POLARIS_MMIO_PAGE_COUNT) return false;
            plan.page_offsets[plan.page_count++] = page;
        }
    }
    if (plan.page_count != POLARIS_MMIO_PAGE_COUNT) return false;
    k_memcpy(out, &plan, sizeof(plan));
    return true;
}
static bool registered(const PolarisMmioBinding *b) {
    return b && object_storage_find(g_bindings, POLARIS_MMIO_BINDING_CAPACITY, b) <
        POLARIS_MMIO_BINDING_CAPACITY;
}
static bool retained_identity(const PolarisMmioBinding *b) {
    if (!registered(b) || !b->initialized || !polaris_profile_valid(b->plan.profile) || !pci_assignment_valid(b->assignment)) return false;
    DeviceResource *resource = pci_assignment_resource(b->assignment);
    return resource && resource->id == b->assignment_id &&
        pci_assignment_owner_process_id(b->assignment) == b->owner_id;
}
static bool owner_live(Process *owner) {
    ProcessExitInfo exit;
    return owner && process_storage_in_use(owner) && owner->initialized &&
        owner->id && !process_exit_info(owner, &exit);
}
static bool kernel_context(VmPageMap *map, frame_t root) {
    AddressSpace *kernel = address_space_kernel();
    return kernel && map == &kernel->page_map && map->root_frame == root &&
        !map->destroy_pending && !(arch_read_cr4() & (1ULL << 17)) &&
        (arch_read_cr3() & 0x000FFFFFFFFFF000ULL) == frame_to_phys(root);
}
bool polaris_mmio_binding_valid(const PolarisMmioBinding *b) {
    u64 flags = irq_save();
    bool valid = registered(b);
    irq_restore(flags);
    return valid;
}
bool polaris_mmio_binding_prepared(const PolarisMmioBinding *b) {
    u64 flags = irq_save();
    bool ready = retained_identity(b) && b->prepared && !b->closing && !b->poisoned &&
        b->mapped_pages == b->plan.page_count && (!b->reservation_mapped || b->memory_mapped) && (!b->engine_mapped_pages || (b->engine_mapped_pages==POLARIS_ENGINE_PAGES && b->vm_mapped)) && (!b->vm_mapped || (b->memory_mapped && !b->reservation_mapped && !b->link_mapped_pages && !b->rebind_enabled)) && b->link_mapped_pages<=POLARIS_LINK_PAGES && b->child_pinned && b->access_pinned &&
        pci_assignment_state(b->assignment) == PCI_ASSIGNMENT_ASSIGNED &&
        owner_live(b->owner) && b->owner->id == b->owner_id;
    irq_restore(flags);
    return ready;
}
u32 polaris_mmio_binding_count(void) {
    u64 flags = irq_save();
    u32 count = object_storage_count(g_bindings, POLARIS_MMIO_BINDING_CAPACITY);
    irq_restore(flags);
    return count;
}
u64 polaris_mmio_binding_identity(const PolarisMmioBinding *b) {
    u64 flags = irq_save();
    u64 id = registered(b) && b->initialized ? b->identity : 0ULL;
    irq_restore(flags);
    return id;
}
u32 polaris_mmio_hold_count(void) {
    u64 flags = irq_save();
    u32 count = object_storage_count(g_holds, POLARIS_MMIO_HOLD_CAPACITY);
    irq_restore(flags);
    return count;
}
bool polaris_mmio_close(PolarisMmioBinding *b) {
    u64 flags = irq_save();
    bool closed = registered(b);
    if (closed) { b->closing = true; b->prepared = false; }
    irq_restore(flags);
    return closed;
}
bool polaris_mmio_hold_acquire(PolarisMmioHold *hold, PolarisMmioBinding *b,
    u64 expected_binding_identity, Process *owner, u64 *out_identity) {
    if (!out_identity) return false;
    *out_identity = 0ULL;
    if (!hold || !expected_binding_identity) return false;
    u64 flags = irq_save();
    bool acquired = false;
    u32 slot = object_storage_empty(g_holds, POLARIS_MMIO_HOLD_CAPACITY);
    if (slot >= POLARIS_MMIO_HOLD_CAPACITY || !g_next_hold_identity ||
        object_storage_find(g_holds, POLARIS_MMIO_HOLD_CAPACITY, hold) < POLARIS_MMIO_HOLD_CAPACITY ||
        !polaris_mmio_binding_prepared(b) || b->identity != expected_binding_identity ||
        b->owner != owner || !owner_live(owner) || b->owner_id != owner->id ||
        pci_assignment_dma_gate_active(b->assignment) ||
        b->active_holds >= POLARIS_MMIO_HOLD_CAPACITY) goto done;
    k_memset(hold, 0, sizeof(*hold));
    hold->binding = b;
    hold->binding_identity = b->identity;
    hold->identity = g_next_hold_identity++;
    hold->initialized = true;
    g_holds[slot] = hold;
    ++b->active_holds;
    *out_identity = hold->identity;
    acquired = true;
done:
    irq_restore(flags);
    return acquired;
}
bool polaris_mmio_hold_release(PolarisMmioHold *hold, u64 expected_hold_identity) {
    if (!hold || !expected_hold_identity) return false;
    u64 flags = irq_save();
    bool released = false;
    u32 slot = object_storage_find(g_holds, POLARIS_MMIO_HOLD_CAPACITY, hold);
    /* Registry membership precedes token dereference. Cleanup does not depend
     * on a live owner, ASSIGNED state, usable capability or prepared admission. */
    if (slot >= POLARIS_MMIO_HOLD_CAPACITY || !hold->initialized ||
        hold->identity != expected_hold_identity) goto done;
    PolarisMmioBinding *b = hold->binding;
    if (!retained_identity(b) || b->identity != hold->binding_identity || !b->active_holds) goto done;
    --b->active_holds;
    g_holds[slot] = 0;
    k_memset(hold, 0, sizeof(*hold));
    released = true;
done:
    irq_restore(flags);
    return released;
}
static PolarisMmioBinding *held_binding(PolarisMmioHold *hold, u64 expected_hold_identity,
    Process *owner) {
    if (!device_mmio_interrupts_enabled() || !expected_hold_identity ||
        object_storage_find(g_holds, POLARIS_MMIO_HOLD_CAPACITY, hold) >= POLARIS_MMIO_HOLD_CAPACITY ||
        !hold->initialized || hold->identity != expected_hold_identity) return 0;
    PolarisMmioBinding *b = hold->binding;
    if (!polaris_mmio_binding_prepared(b) || b->identity != hold->binding_identity ||
        b->owner != owner || !owner_live(owner) || owner->id != b->owner_id ||
        pci_assignment_dma_gate_active(b->assignment) || !b->active_holds ||
        !kernel_context(b->map, b->root_frame)) return 0;
    return b;
}
static bool read_leaf(PolarisMmioBinding *b, u32 page, u32 slot, u32 offset, u32 *out) {
    u64 address = b->virtual_base + (u64)slot * VM_PAGE_SIZE;
    frame_t frame;
    vm_flags_t flags;
    if (!vmm_query_page(b->map, address, &frame, &flags) ||
        frame != phys_to_frame(b->plan.bar.base + page) || flags != (VM_DEVICE | (((b->rebind_enabled && page==b->plan.profile->access.rebind_page) || (b->dp_enabled && page==b->plan.profile->dp.page)) ? VM_WRITE : 0)) ||
        !device_mmio_interrupts_enabled()) return false;
    /* No IRQ-off section spans this load. The retained hold prevents teardown.
     * A stalled physical transaction has no software-enforced bus timeout. */
    *out = device_mmio_load32(address + (offset & (VM_PAGE_SIZE - 1ULL)));
    return true;
}
bool polaris_mmio_read_held(PolarisMmioHold *hold, u64 expected_hold_identity,
    Process *owner, u32 pipe, PolarisDisplayRegister field, u32 *out) {
    if (!out) return false;
    *out = 0;
    PolarisMmioBinding *b = held_binding(hold, expected_hold_identity, owner);
    if (!b) return false;
    u32 offset;
    if (!jcos_polaris_register_offset(pipe, field, b->plan.bar.size, &offset)) return false;
    u32 page = offset & ~(u32)(VM_PAGE_SIZE - 1ULL), slot = 0;
    while (slot < b->plan.page_count && b->plan.page_offsets[slot] != page) ++slot;
    if (slot == b->plan.page_count) return false;
    return read_leaf(b, page, slot, offset, out);
}
bool polaris_mmio_read_witness_held(PolarisMmioHold *hold,u64 expected_hold_identity,
    Process *owner,u32 pipe,PolarisPlaneWitnessRegister field,u32 *out) {
    if (!out) return false;
    *out=0;
    PolarisMmioBinding *b=held_binding(hold,expected_hold_identity,owner);
    u32 offset;
    if (!b || !jcos_polaris_witness_offset(pipe,field,b->plan.bar.size,&offset)) return false;
    u32 page=offset&~0xFFFU,slot=0;
    while (slot<b->plan.page_count && b->plan.page_offsets[slot]!=page) ++slot;
    return slot<b->plan.page_count && read_leaf(b,page,slot,offset,out);
}
bool polaris_mmio_read_location_held(PolarisMmioHold *hold, u64 expected_hold_identity,
    Process *owner, PolarisLocationRegister field, u32 *out) {
    if (!out) return false;
    *out = 0;
    if ((u32)field >= POLARIS_LOCATION_COUNT) return false;
    PolarisMmioBinding *b = held_binding(hold, expected_hold_identity, owner);
    if (!b || !b->location_mapped) return false;
    u32 offset = field == POLARIS_LOCATION_MC_FB ?
        POLARIS_MC_VM_FB_LOCATION_BYTE : POLARIS_HDP_NONSURFACE_BASE_BYTE;
    if (offset + 4ULL > b->plan.bar.size) return false;
    return read_leaf(b, offset & ~0xFFFU, b->plan.page_count, offset, out);
}
bool polaris_mmio_read_memory_held(PolarisMmioHold *hold,u64 id,Process *owner,
    PolarisMemoryField field,u32 *out) {
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,id,owner);
    if(!b || !b->supervised || !b->memory_mapped || !b->location_mapped ||
        b->link_mapped_pages || b->rebind_enabled || (u32)field>=POLARIS_MEMORY_FIELDS)return false;
    static const u32 offsets[POLARIS_MEMORY_FIELDS]={POLARIS_MC_VM_FB_LOCATION_BYTE,
        POLARIS_HDP_NONSURFACE_BASE_BYTE,POLARIS_MEMORY_SIZE_BYTE,POLARIS_MEMORY_FB_OFFSET_BYTE};
    u32 offset=offsets[field];
    if(offset+4ULL>b->plan.bar.size)return false;
    u32 slot=b->plan.page_count+(field==POLARIS_MEMORY_SIZE ? 1U+POLARIS_LINK_PAGES:0U);
    return read_leaf(b,offset&~0xFFFU,slot,offset,out);
}
bool polaris_mmio_read_vm_held(PolarisMmioHold *hold,u64 id,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,id,owner);u32 offset=0;
    if(!b || !b->supervised || !b->vm_mapped || !b->memory_mapped || !b->location_mapped ||
        b->reservation_mapped || b->link_mapped_pages || b->rebind_enabled ||
        !polaris_vm_offset(field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,slot=b->plan.page_count;
    if(page==POLARIS_VM_PAGE)slot+=3U+POLARIS_LINK_PAGES;
    else if(page!=0x2000U)return false;
    return read_leaf(b,page,slot,offset,out);
}
bool polaris_mmio_read_engine_held(PolarisMmioHold *hold,u64 id,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,id,owner);u32 offset=0;
    if(!b || !b->supervised || b->engine_mapped_pages!=POLARIS_ENGINE_PAGES ||
        !b->vm_mapped || !b->memory_mapped || !b->location_mapped || b->reservation_mapped ||
        b->link_mapped_pages || b->rebind_enabled || !polaris_engine_offset(field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU;
    for(u32 i=0;i<POLARIS_ENGINE_PAGES;++i){u32 expected=0;
        if(polaris_engine_page(i,&expected) && expected==page)
            return read_leaf(b,page,b->plan.page_count+4U+POLARIS_LINK_PAGES+i,offset,out);
    }
    return false;
}
bool polaris_mmio_read_surface_held(PolarisMmioHold *hold,u64 id,Process *owner,u32 pipe,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,id,owner);u32 offset=0;
    if(!b || !b->supervised || !b->memory_mapped || !b->location_mapped || b->reservation_mapped ||
        b->link_mapped_pages || b->rebind_enabled ||
        !polaris_surfaces_offset(pipe,field,b->plan.bar.size,&offset))return false;
    if(b->inventory_prepared){if(!b->vm_mapped || b->engine_mapped_pages!=POLARIS_ENGINE_PAGES)return false;}
    else if(b->vm_mapped || b->engine_mapped_pages)return false;
    u32 page=offset&~0xFFFU,slot=0;
    while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;
    return slot<b->plan.page_count && read_leaf(b,page,slot,offset,out);
}
bool polaris_mmio_read_pipe_state_held(PolarisMmioHold *hold,u64 id,Process *owner,u32 pipe,PolarisPipeStateField field,u32 *out){
    if(!out)return false;*out=0;PolarisMmioBinding *b=held_binding(hold,id,owner);u32 offset=0;
    if(!b || !b->supervised || !b->pipe_state_prepared || !b->inventory_prepared ||
       !b->location_mapped || !b->memory_mapped || !b->vm_mapped || b->reservation_mapped ||
       b->engine_mapped_pages!=POLARIS_ENGINE_PAGES || b->link_mapped_pages || b->rebind_enabled ||
       !polaris_pipe_state_offset(pipe,field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,slot=0;
    if((u32)field<3){if(page)return false;slot=b->plan.page_count+4U+POLARIS_LINK_PAGES;}
    else{while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;if(slot==b->plan.page_count)return false;}
    return read_leaf(b,page,slot,offset,out);
}
bool polaris_mmio_read_link_held(PolarisMmioHold *hold,u64 identity,Process *owner,
    u32 unit,PolarisLinkRegister field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,identity,owner);u32 offset=0;
    if(!b || b->rebind_enabled || b->link_mapped_pages!=POLARIS_LINK_PAGES ||
        !jcos_polaris_link_offset(unit,field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,i=0;while(i<POLARIS_LINK_PAGES && b->plan.profile->access.link_pages[i]!=page)++i;
    return i<POLARIS_LINK_PAGES && read_leaf(b,page,b->plan.page_count+1+i,offset,out);
}
bool polaris_mmio_read_reservation_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,identity,owner);
    if(!b || !b->supervised || !b->memory_mapped ||
        b->link_mapped_pages || b->rebind_enabled || field>1)return false;
    if(b->inventory_prepared){
        if(!b->location_mapped || !b->vm_mapped || b->engine_mapped_pages!=POLARIS_ENGINE_PAGES || b->reservation_mapped)return false;
    }else if(!b->reservation_mapped)return false;
    u32 offset=field?POLARIS_VIEWPORT_SIZE_BYTE:POLARIS_VGA_CONTROL_BYTE;
    u32 page=offset&~0xFFFU,slot=b->plan.page_count+2U+POLARIS_LINK_PAGES;
    if(b->inventory_prepared)slot=b->plan.page_count+4U+POLARIS_LINK_PAGES;
    if(offset+4ULL>b->plan.bar.size)return false;
    if(field){
        slot=0;while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;
        if(slot==b->plan.page_count)return false;
    }
    return read_leaf(b,page,slot,offset,out);
}

bool polaris_mmio_read_timing_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,identity,owner);u32 offset=0;
    if(!b || b->rebind_enabled || b->link_mapped_pages!=POLARIS_LINK_PAGES ||
        !jcos_polaris_timing_offset(field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,slot=0;
    while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;
    if(slot<b->plan.page_count)return read_leaf(b,page,slot,offset,out);
    for(u32 i=0;i<POLARIS_LINK_PAGES;++i)if(b->plan.profile->access.link_pages[i]==page)return read_leaf(b,page,b->plan.page_count+1+i,offset,out);
    return false;
}

bool polaris_mmio_read_stream_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,identity,owner);u32 offset=0;
    if(!b || b->rebind_enabled || b->link_mapped_pages!=POLARIS_LINK_PAGES ||
        !jcos_polaris_stream_offset(field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,slot=0;
    while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;
    if(slot<b->plan.page_count)return read_leaf(b,page,slot,offset,out);
    for(u32 i=0;i<POLARIS_LINK_PAGES;++i)if(b->plan.profile->access.link_pages[i]==page)return read_leaf(b,page,b->plan.page_count+1+i,offset,out);
    return false;
}

bool polaris_mmio_read_vertical_held(PolarisMmioHold *hold,u64 identity,Process *owner,u32 field,u32 *out){
    if(!out)return false;*out=0;
    PolarisMmioBinding *b=held_binding(hold,identity,owner);u32 offset=0;
    if(!b || b->rebind_enabled || b->link_mapped_pages!=POLARIS_LINK_PAGES ||
        !jcos_polaris_vertical_offset(field,b->plan.bar.size,&offset))return false;
    u32 page=offset&~0xFFFU,slot=0;
    while(slot<b->plan.page_count && b->plan.page_offsets[slot]!=page)++slot;
    return slot<b->plan.page_count && read_leaf(b,page,slot,offset,out);
}

static bool cleanup_locked(PolarisMmioBinding *b) {
    if (!polaris_mmio_close(b) || !retained_identity(b) || b->poisoned || b->active_holds)
        return false;
    if (b->link_mapped_pages>POLARIS_LINK_PAGES || b->engine_mapped_pages>POLARIS_ENGINE_PAGES ||
        ((b->mapped_pages || b->location_mapped || b->memory_mapped || b->reservation_mapped || b->vm_mapped || b->engine_mapped_pages || b->link_mapped_pages) && !kernel_context(b->map, b->root_frame))) return false;
    while(b->engine_mapped_pages){
        u32 i=b->engine_mapped_pages-1,page=0;
        if(!polaris_engine_page(i,&page))return false;
        u64 address=b->virtual_base+(u64)(b->plan.page_count+4U+POLARIS_LINK_PAGES+i)*VM_PAGE_SIZE;
        frame_t expected=phys_to_frame(b->plan.bar.base+page),actual=FRAME_INVALID,old=FRAME_INVALID;vm_flags_t permissions=0;
        if(!vmm_query_page(b->map,address,&actual,&permissions) || actual!=expected ||
            permissions!=VM_DEVICE || !vmm_unmap_page(b->map,address,&old))return false;
        --b->engine_mapped_pages;
        if(old!=expected){b->poisoned=true;return false;}
    }
    if(b->vm_mapped){
        u64 address=b->virtual_base+(u64)(b->plan.page_count+3U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
        frame_t expected=phys_to_frame(b->plan.bar.base+POLARIS_VM_PAGE),actual=FRAME_INVALID,old=FRAME_INVALID;vm_flags_t permissions=0;
        if(!vmm_query_page(b->map,address,&actual,&permissions) || actual!=expected ||
            permissions!=VM_DEVICE || !vmm_unmap_page(b->map,address,&old))return false;
        b->vm_mapped=false;
        if(old!=expected){b->poisoned=true;return false;}
    }
    if(b->reservation_mapped){
        u64 address=b->virtual_base+(u64)(b->plan.page_count+2U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
        frame_t expected=phys_to_frame(b->plan.bar.base),actual=FRAME_INVALID,old=FRAME_INVALID;vm_flags_t permissions=0;
        if(!vmm_query_page(b->map,address,&actual,&permissions) || actual!=expected ||
            permissions!=VM_DEVICE || !vmm_unmap_page(b->map,address,&old))return false;
        b->reservation_mapped=false;
        if(old!=expected){b->poisoned=true;return false;}
    }
    if(b->memory_mapped){
        u64 address=b->virtual_base+(u64)(b->plan.page_count+1U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
        frame_t expected=phys_to_frame(b->plan.bar.base+(POLARIS_MEMORY_SIZE_BYTE&~0xFFFU));
        frame_t actual=FRAME_INVALID,old=FRAME_INVALID;vm_flags_t permissions=0;
        if(!vmm_query_page(b->map,address,&actual,&permissions) || actual!=expected ||
            permissions!=VM_DEVICE || !vmm_unmap_page(b->map,address,&old))return false;
        b->memory_mapped=false;
        if(old!=expected){b->poisoned=true;return false;}
    }
    while(b->link_mapped_pages){
        u32 i=b->link_mapped_pages-1;u64 address=b->virtual_base+(u64)(b->plan.page_count+1+i)*VM_PAGE_SIZE;
        frame_t expected=phys_to_frame(b->plan.bar.base+b->plan.profile->access.link_pages[i]),actual=FRAME_INVALID,old=FRAME_INVALID;vm_flags_t permissions=0;
        if(!vmm_query_page(b->map,address,&actual,&permissions) || actual!=expected || permissions!=(VM_DEVICE|((b->dp_enabled && b->plan.profile->access.link_pages[i]==b->plan.profile->dp.page)?VM_WRITE:0)) ||
            !vmm_unmap_page(b->map,address,&old))return false;
        --b->link_mapped_pages;
        if(old!=expected){b->poisoned=true;return false;}
    }
    if (b->location_mapped) {
        u64 address = b->virtual_base + (u64)b->plan.page_count * VM_PAGE_SIZE;
        frame_t expected = phys_to_frame(b->plan.bar.base + 0x2000ULL);
        frame_t actual = FRAME_INVALID, old = FRAME_INVALID;
        vm_flags_t permissions = 0;
        if (!vmm_query_page(b->map, address, &actual, &permissions) ||
            actual != expected || permissions != VM_DEVICE ||
            !vmm_unmap_page(b->map, address, &old)) return false;
        b->location_mapped = false;
        if (old != expected) { b->poisoned = true; return false; }
    }
    while (b->mapped_pages) {
        u32 i = b->mapped_pages - 1U;
        u64 address = b->virtual_base + (u64)i * VM_PAGE_SIZE;
        frame_t expected = phys_to_frame(b->plan.bar.base + b->plan.page_offsets[i]);
        frame_t actual = FRAME_INVALID, old = FRAME_INVALID;
        vm_flags_t permissions = 0;
        if (!vmm_query_page(b->map, address, &actual, &permissions) ||
            actual != expected || permissions != (VM_DEVICE | ((b->rebind_enabled && b->plan.page_offsets[i]==b->plan.profile->access.rebind_page) ? VM_WRITE : 0)) ||
            !vmm_unmap_page(b->map, address, &old)) return false;
        --b->mapped_pages; /* Removal committed; retain the remaining exact prefix. */
        if (old != expected) { b->poisoned = true; return false; }
    }
    if (b->access_pinned) {
        if (!pci_assignment_access_release(b->assignment, b->owner_id)) return false;
        b->access_pinned = false;
    }
    if (b->child_pinned) {
        if (!pci_assignment_child_release(b->assignment, b->owner_id)) return false;
        b->child_pinned = false;
    }
    u32 slot = object_storage_find(g_bindings, POLARIS_MMIO_BINDING_CAPACITY, b);
    g_bindings[slot] = 0;
    k_memset(b, 0, sizeof(*b));
    return true;
}
bool polaris_mmio_cleanup(PolarisMmioBinding *b) {
    u64 flags = irq_save();
    bool cleaned = cleanup_locked(b);
    irq_restore(flags);
    return cleaned;
}
static bool current_plan(const BootInfo *boot, PciAssignment *assignment,
    u64 owner_id, PolarisMmioPlan *plan) {
    const PciDevice *device = pci_assignment_enumerated_device(assignment);
    DisplayProbeInfo info;
    if (!device) return false;
    /* Record command first: a malformed/disappearing config must not erase an
     * observation made before the full inventory decoder rejected it. */
    u16 command = pci_config_read16(device->address, 4U);
    if ((command & PCI_COMMAND_BUS_MASTER) &&
        !pci_assignment_note_inherited_bus_master(assignment, owner_id)) return false;
    if (command == 0xFFFFU || !display_probe_read(device, &info)) return false;
    if ((info.command & PCI_COMMAND_BUS_MASTER) &&
        !pci_assignment_note_inherited_bus_master(assignment, owner_id)) return false;
    if (!info.pm_offset || info.pm_offset > 0xF8U) return false;
    u16 pmc = pci_config_read16(device->address, (u16)(info.pm_offset + 2U));
    if (!(pmc & 7U) || (pmc & 7U) > 3U || pmc == 0xFFFFU) return false;
    u16 pmcsr = pci_config_read16(device->address, (u16)(info.pm_offset + 4U));
    return polaris_mmio_plan(boot, device, &info, pmcsr, plan);
}
static bool page_not_ram(const BootInfo *boot, u64 physical) {
    if (!boot->memory_map || !boot->memory_map_size ||
        boot->memory_map_descriptor_size < sizeof(BootMemoryDescriptor) ||
        boot->memory_map_size % boot->memory_map_descriptor_size ||
        boot->memory_map_size / boot->memory_map_descriptor_size > 4096ULL ||
        boot->memory_map > ~0ULL - boot->memory_map_size) return false;
    for (u64 offset = 0; offset < boot->memory_map_size; offset += boot->memory_map_descriptor_size) {
        const BootMemoryDescriptor *d = (const BootMemoryDescriptor *)(u64)(boot->memory_map + offset);
        if (!d->number_of_pages) continue;
        if (d->number_of_pages > (~0ULL - d->physical_start) / VM_PAGE_SIZE) return false;
        u64 end = d->physical_start + d->number_of_pages * VM_PAGE_SIZE;
        if (physical < end && d->physical_start < physical + VM_PAGE_SIZE && d->type != 11U)
            return false;
    }
    /* PCI MMIO may be absent from the UEFI map. The complete BAR descriptor,
     * not absence here, supplies its extent; conflicting entries are refused. */
    return true;
}
static bool prepare(PolarisMmioBinding *b, const BootInfo *boot,
    PciAssignment *assignment, Process *owner, CapabilityHandle assignment_handle,bool supervised) {
    if (!b || !boot || !assignment || !owner) return false;
    u64 flags = irq_save();
    bool result = false;
    if (registered(b) || !owner_live(owner) || (supervised ? owner!=process_kernel() : owner->kernel) ||
        !pci_assignment_authorized(assignment, owner, assignment_handle) ||
        pci_assignment_dma_gate_active(assignment)) goto done;
    for (u32 i = 0; i < POLARIS_MMIO_BINDING_CAPACITY; ++i) {
        const PolarisMmioBinding *other = g_bindings[i];
        if (other && other->assignment == assignment) goto done;
    }
    u32 slot = object_storage_empty(g_bindings, POLARIS_MMIO_BINDING_CAPACITY);
    AddressSpace *kernel = address_space_kernel();
    if (slot == POLARIS_MMIO_BINDING_CAPACITY || !g_next_binding_identity || !kernel ||
        !kernel_context(&kernel->page_map, kernel->page_map.root_frame) ||
        !vmm_device_memory_supported()) goto done;
    PolarisMmioPlan plan;
    if (!current_plan(boot, assignment, owner->id, &plan)) goto done;
    u64 window = POLARIS_MMIO_WINDOW_BASE + (u64)slot * POLARIS_MMIO_WINDOW_STRIDE;
    for (u32 i = 0; i < plan.page_count; ++i) {
        u64 physical = plan.bar.base + plan.page_offsets[i], direct = 0;
        if (!page_not_ram(boot, physical) || !physmap_virtual_address(physical, &direct) ||
            vmm_query_page(&kernel->page_map, physical, 0, 0) ||
            vmm_query_page(&kernel->page_map, direct, 0, 0) ||
            vmm_query_page(&kernel->page_map, window + (u64)i * VM_PAGE_SIZE, 0, 0)) goto done;
    }
    k_memset(b, 0, sizeof(*b));
    b->supervised=supervised;
    b->assignment = assignment;
    b->identity = g_next_binding_identity++;
    b->assignment_id = pci_assignment_resource(assignment)->id;
    b->owner = owner;
    b->owner_id = owner->id;
    b->map = &kernel->page_map;
    b->root_frame = b->map->root_frame;
    b->virtual_base = window;
    k_memcpy(&b->plan, &plan, sizeof(plan));
    b->initialized = true;
    g_bindings[slot] = b; /* Publish the cleanup ledger before acquiring pins. */
    if (!pci_assignment_child_acquire(assignment, owner, assignment_handle)) goto rollback;
    b->child_pinned = true;
    if (!pci_assignment_access_acquire(assignment, owner->id)) goto rollback;
    b->access_pinned = true;
    for (u32 i = 0; i < plan.page_count; ++i) {
        if (!vmm_map_page(b->map, window + (u64)i * VM_PAGE_SIZE,
                phys_to_frame(plan.bar.base + plan.page_offsets[i]), VM_DEVICE)) goto rollback;
        ++b->mapped_pages;
    }
    PolarisMmioPlan after;
    if (!current_plan(boot, assignment, owner->id, &after) ||
        !same_bytes(&after, &plan, sizeof(plan))) goto rollback;
    b->prepared = true;
    result = true;
    goto done;
rollback:
    (void)cleanup_locked(b); /* Failure retains the ledger and unreleased pins. */
done:
    irq_restore(flags);
    return result;
}


bool polaris_mmio_prepare_location(PolarisMmioBinding *b, const BootInfo *boot,
    Process *owner, u64 expected_binding_identity) {
    if (!boot || !expected_binding_identity) return false;
    u64 flags = irq_save();
    bool result = false;
    if (!polaris_mmio_binding_prepared(b) || b->identity != expected_binding_identity ||
        b->owner != owner || b->active_holds || b->location_mapped ||
        pci_assignment_dma_gate_active(b->assignment) ||
        !kernel_context(b->map, b->root_frame) || !vmm_device_memory_supported()) goto done;
    PolarisMmioPlan before, after;
    if (!current_plan(boot, b->assignment, b->owner_id, &before) ||
        !same_bytes(&before, &b->plan, sizeof(before))) goto done;
    u64 physical = b->plan.bar.base + 0x2000ULL, direct = 0;
    u64 address = b->virtual_base + (u64)b->plan.page_count * VM_PAGE_SIZE;
    if (POLARIS_MC_VM_FB_LOCATION_BYTE / VM_PAGE_SIZE != 2U ||
        POLARIS_HDP_NONSURFACE_BASE_BYTE / VM_PAGE_SIZE != 2U ||
        !page_not_ram(boot, physical) || !physmap_virtual_address(physical, &direct) ||
        vmm_query_page(b->map, physical, 0, 0) || vmm_query_page(b->map, direct, 0, 0) ||
        vmm_query_page(b->map, address, 0, 0) ||
        !vmm_map_page(b->map, address, phys_to_frame(physical), VM_DEVICE)) goto done;
    b->location_mapped = true; /* Publish before post-map revalidation. */
    if (!current_plan(boot, b->assignment, b->owner_id, &after) ||
        !same_bytes(&after, &b->plan, sizeof(after))) {
        (void)polaris_mmio_close(b);
        goto done; /* The existing ledger owns the fifth leaf and both pins. */
    }
    result = true;
done:
    irq_restore(flags);
    return result;
}


bool polaris_mmio_prepare_memory(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
        !b->supervised || b->active_holds || !b->location_mapped || b->memory_mapped ||
        b->link_mapped_pages || b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) ||
        !kernel_context(b->map,b->root_frame) || !vmm_device_memory_supported())goto done;
    PolarisMmioPlan before,after;
    if(!current_plan(boot,b->assignment,b->owner_id,&before) || !same_bytes(&before,&b->plan,sizeof(before)))goto done;
    u32 page=POLARIS_MEMORY_SIZE_BYTE&~0xFFFU;
    u64 physical=b->plan.bar.base+page,direct=0;
    u64 address=b->virtual_base+(u64)(b->plan.page_count+1U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
    if(page+VM_PAGE_SIZE>b->plan.bar.size || !page_not_ram(boot,physical) ||
        !physmap_virtual_address(physical,&direct) || vmm_query_page(b->map,physical,0,0) ||
        vmm_query_page(b->map,direct,0,0) || vmm_query_page(b->map,address,0,0) ||
        !vmm_map_page(b->map,address,phys_to_frame(physical),VM_DEVICE))goto done;
    b->memory_mapped=true;
    if(!current_plan(boot,b->assignment,b->owner_id,&after) || !same_bytes(&after,&b->plan,sizeof(after))){
        (void)polaris_mmio_close(b);goto done;
    }
    ok=true;
done:irq_restore(saved);return ok;
}

bool polaris_mmio_prepare_reservation(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
        !b->supervised || b->active_holds || !b->memory_mapped || b->reservation_mapped || b->vm_mapped ||
        b->link_mapped_pages || b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) ||
        !kernel_context(b->map,b->root_frame) || !vmm_device_memory_supported())goto done;
    PolarisMmioPlan before,after;
    if(!current_plan(boot,b->assignment,b->owner_id,&before) || !same_bytes(&before,&b->plan,sizeof(before)))goto done;
    u64 physical=b->plan.bar.base,direct=0;
    u64 address=b->virtual_base+(u64)(b->plan.page_count+2U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
    if(VM_PAGE_SIZE>b->plan.bar.size || !page_not_ram(boot,physical) ||
        !physmap_virtual_address(physical,&direct) || vmm_query_page(b->map,physical,0,0) ||
        vmm_query_page(b->map,direct,0,0) || vmm_query_page(b->map,address,0,0) ||
        !vmm_map_page(b->map,address,phys_to_frame(physical),VM_DEVICE))goto done;
    b->reservation_mapped=true;
    if(!current_plan(boot,b->assignment,b->owner_id,&after) || !same_bytes(&after,&b->plan,sizeof(after))){
        (void)polaris_mmio_close(b);goto done;
    }
    ok=true;
done:irq_restore(saved);return ok;
}
bool polaris_mmio_prepare_vm(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
        !b->supervised || b->active_holds || !b->memory_mapped || b->reservation_mapped || b->vm_mapped ||
        b->link_mapped_pages || b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) ||
        !kernel_context(b->map,b->root_frame) || !vmm_device_memory_supported())goto done;
    PolarisMmioPlan before,after;
    if(!current_plan(boot,b->assignment,b->owner_id,&before) || !same_bytes(&before,&b->plan,sizeof(before)))goto done;
    u64 physical=b->plan.bar.base+POLARIS_VM_PAGE,direct=0;
    u64 address=b->virtual_base+(u64)(b->plan.page_count+3U+POLARIS_LINK_PAGES)*VM_PAGE_SIZE;
    if(POLARIS_VM_PAGE+VM_PAGE_SIZE>b->plan.bar.size || !page_not_ram(boot,physical) ||
        !physmap_virtual_address(physical,&direct) || vmm_query_page(b->map,physical,0,0) ||
        vmm_query_page(b->map,direct,0,0) || vmm_query_page(b->map,address,0,0) ||
        !vmm_map_page(b->map,address,phys_to_frame(physical),VM_DEVICE))goto done;
    b->vm_mapped=true;
    if(!current_plan(boot,b->assignment,b->owner_id,&after) || !same_bytes(&after,&b->plan,sizeof(after))){
        (void)polaris_mmio_close(b);goto done;
    }
    ok=true;
done:irq_restore(saved);return ok;
}
bool polaris_mmio_prepare_engine(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false,staging=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
        !b->supervised || b->active_holds || !b->vm_mapped || !b->memory_mapped || b->engine_mapped_pages ||
        b->reservation_mapped || b->link_mapped_pages || b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) ||
        !kernel_context(b->map,b->root_frame) || !vmm_device_memory_supported())goto done;
    PolarisMmioPlan before,after;
    if(!current_plan(boot,b->assignment,b->owner_id,&before) || !same_bytes(&before,&b->plan,sizeof(before)))goto done;
    staging=true;
    for(u32 i=0;i<POLARIS_ENGINE_PAGES;++i){
        u32 page=0;if(!polaris_engine_page(i,&page))goto done;
        u64 physical=b->plan.bar.base+page,direct=0;
        u64 address=b->virtual_base+(u64)(b->plan.page_count+4U+POLARIS_LINK_PAGES+i)*VM_PAGE_SIZE;
        if(page+VM_PAGE_SIZE>b->plan.bar.size || !page_not_ram(boot,physical) ||
            !physmap_virtual_address(physical,&direct) || vmm_query_page(b->map,physical,0,0) ||
            vmm_query_page(b->map,direct,0,0) || vmm_query_page(b->map,address,0,0) ||
            !vmm_map_page(b->map,address,phys_to_frame(physical),VM_DEVICE))goto done;
        ++b->engine_mapped_pages;
    }
    if(!current_plan(boot,b->assignment,b->owner_id,&after) || !same_bytes(&after,&b->plan,sizeof(after)))goto done;
    ok=true;
done:if(staging && !ok)(void)polaris_mmio_close(b);irq_restore(saved);return ok;
}
bool polaris_mmio_prepare_inventory(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
       !b->supervised || b->active_holds || b->inventory_prepared || !b->location_mapped ||
       !b->memory_mapped || !b->vm_mapped || b->engine_mapped_pages!=POLARIS_ENGINE_PAGES ||
       b->reservation_mapped || b->link_mapped_pages || b->rebind_enabled ||
       pci_assignment_dma_gate_active(b->assignment) || !kernel_context(b->map,b->root_frame) ||
       !vmm_device_memory_supported())goto done;
    PolarisMmioPlan current;
    if(!current_plan(boot,b->assignment,b->owner_id,&current) || !same_bytes(&current,&b->plan,sizeof(current)))goto done;
    b->inventory_prepared=true;ok=true;
done:irq_restore(saved);return ok;
}
bool polaris_mmio_prepare_pipe_state(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;u64 saved=irq_save();bool ok=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner ||
       !b->supervised || b->active_holds || !b->inventory_prepared || b->pipe_state_prepared ||
       !b->location_mapped || !b->memory_mapped || !b->vm_mapped ||
       b->engine_mapped_pages!=POLARIS_ENGINE_PAGES || b->reservation_mapped || b->link_mapped_pages ||
       b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) || !kernel_context(b->map,b->root_frame))goto done;
    PolarisMmioPlan current;
    if(!current_plan(boot,b->assignment,b->owner_id,&current) || !same_bytes(&current,&b->plan,sizeof(current)))goto done;
    for(u32 pipe=0;pipe<6;++pipe)for(u32 field=0;field<7;++field){u32 offset;
        if(!polaris_pipe_state_offset(pipe,(PolarisPipeStateField)field,b->plan.bar.size,&offset))goto done;
    }
    b->pipe_state_prepared=true;ok=true;
done:irq_restore(saved);return ok;
}
bool polaris_mmio_prepare_links(PolarisMmioBinding *b,const BootInfo *boot,Process *owner,u64 identity){
    if(!boot || !identity)return false;
    u64 saved=irq_save();bool ok=false,staging=false;
    if(!polaris_mmio_binding_prepared(b) || b->identity!=identity || b->owner!=owner || b->active_holds || b->link_mapped_pages ||
        b->memory_mapped || b->rebind_enabled || pci_assignment_dma_gate_active(b->assignment) || !kernel_context(b->map,b->root_frame) || !vmm_device_memory_supported())goto done;
    PolarisMmioPlan before,after;
    if(!current_plan(boot,b->assignment,b->owner_id,&before) || !same_bytes(&before,&b->plan,sizeof(before)))goto done;
    staging=true;
    for(u32 i=0;i<POLARIS_LINK_PAGES;++i){
        u64 physical=b->plan.bar.base+b->plan.profile->access.link_pages[i],direct=0,address=b->virtual_base+(u64)(b->plan.page_count+1+i)*VM_PAGE_SIZE;
        if(b->plan.profile->access.link_pages[i]+VM_PAGE_SIZE>b->plan.bar.size || !page_not_ram(boot,physical) || !physmap_virtual_address(physical,&direct) ||
            vmm_query_page(b->map,physical,0,0) || vmm_query_page(b->map,direct,0,0) || vmm_query_page(b->map,address,0,0) ||
            !vmm_map_page(b->map,address,phys_to_frame(physical),VM_DEVICE))goto done;
        ++b->link_mapped_pages; /* Ledger published before another map or post-check. */
    }
    if(!current_plan(boot,b->assignment,b->owner_id,&after) || !same_bytes(&after,&b->plan,sizeof(after))){(void)polaris_mmio_close(b);goto done;}
    ok=true;
done:if(staging && !ok)(void)polaris_mmio_close(b);irq_restore(saved);return ok;
}

bool polaris_mmio_prepare(PolarisMmioBinding *b,const BootInfo *boot,PciAssignment *a,Process *o,CapabilityHandle cap) {
    return prepare(b,boot,a,o,cap,false);
}
bool polaris_mmio_prepare_supervised(PolarisMmioBinding *b,const BootInfo *boot,PciAssignment *a,CapabilityHandle cap) {
    return prepare(b,boot,a,process_kernel(),cap,true);
}
static PolarisMmioBinding *rebind_binding(PolarisMmioHold *h,u64 id) {
    if (!id || !device_mmio_interrupts_enabled() ||
        object_storage_find(g_holds,POLARIS_MMIO_HOLD_CAPACITY,h)>=POLARIS_MMIO_HOLD_CAPACITY ||
        !h->initialized || h->identity!=id) return 0;
    PolarisMmioBinding *b=h->binding;
    FramebufferScanoutStatus status; framebuffer_scanout_status(&status);
    if (!retained_identity(b) || b->identity!=h->binding_identity || !b->supervised ||
        b->owner!=process_kernel() || !b->owner->kernel || !owner_live(b->owner) || !vmm_device_memory_supported() || b->closing || b->poisoned ||
        !b->prepared || b->mapped_pages!=4 || !b->child_pinned || !b->access_pinned ||
        b->active_holds!=1 || pci_assignment_dma_gate_active(b->assignment) ||
        status.state!=FRAMEBUFFER_SCANOUT_RETIRED || !framebuffer_writers_idle() ||
        !kernel_context(b->map,b->root_frame)) return 0;
    PciAssignmentState state=pci_assignment_state(b->assignment);
    if (state!=PCI_ASSIGNMENT_ASSIGNED && !(state==PCI_ASSIGNMENT_QUARANTINED && b->rebind_enabled)) return 0;
    return b;
}
bool polaris_mmio_enable_rebind(PolarisMmioHold *h,u64 id) {
    PolarisMmioBinding *b=rebind_binding(h,id);
    if (!b || b->memory_mapped || b->rebind_enabled || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
        pci_assignment_state(b->assignment)!=PCI_ASSIGNMENT_ASSIGNED || b->plan.page_offsets[0]!=b->plan.profile->access.rebind_page) return false;
    if (!vmm_set_writable(b->map,b->virtual_base,phys_to_frame(b->plan.bar.base+b->plan.profile->access.rebind_page),VM_DEVICE,true)) return false;
    b->rebind_enabled=true; b->rebind_next=0; return true;
}
bool polaris_mmio_arm_recovery(PolarisMmioHold *h,u64 id) {
    PolarisMmioBinding *b=rebind_binding(h,id);
    if (!b || !b->rebind_enabled || b->recovery_armed ||
        display_direct_state()!=DISPLAY_LEASE_KERNEL ||
        pci_assignment_state(b->assignment)!=PCI_ASSIGNMENT_QUARANTINED) return false;
    b->recovery_armed=true; b->rebind_next=0;b->vtotal_next=0;b->dp_next=0;b->dp_stream_valid=false; return true;
}
bool polaris_mmio_rebind_write(PolarisMmioHold *h,u64 id,PolarisDisplayRegister f,u32 value) {
    PolarisMmioBinding *b=rebind_binding(h,id);
    if (!b || !b->rebind_enabled || b->rebind_next>=2 ||
        (b->vtotal_enabled && b->recovery_armed && b->vtotal_next!=3) ||
        (b->dp_enabled && b->recovery_armed && b->dp_next!=5) ||
        display_direct_state()!=DISPLAY_LEASE_KERNEL ||
        f!=(b->rebind_next ? POLARIS_REG_PRIMARY_LOW : POLARIS_REG_PRIMARY_HIGH) ||
        value!=(b->rebind_next ? (u32)b->plan.profile->surface.gpu_address : (u32)(b->plan.profile->surface.gpu_address>>32)) ||
        (b->recovery_armed != (pci_assignment_state(b->assignment)==PCI_ASSIGNMENT_QUARANTINED))) return false;
    frame_t frame; vm_flags_t flags; u32 offset;
    if (!vmm_query_page(b->map,b->virtual_base,&frame,&flags) ||
        frame!=phys_to_frame(b->plan.bar.base+b->plan.profile->access.rebind_page) || flags!=(VM_DEVICE|VM_WRITE) ||
        !jcos_polaris_register_offset(b->plan.profile->pipeline.pipe,f,b->plan.bar.size,&offset)) return false;
    ++b->rebind_next; /* Consume before store; never silently replay an ambiguous operation. */
    device_mmio_store32(b->virtual_base+(offset&0xFFFU),value); return true;
}
bool polaris_mmio_rebind_read(PolarisMmioHold *h,u64 id,u32 selector,u32 *out) {
    if (!out) return false;
    *out=0; PolarisMmioBinding *b=rebind_binding(h,id); u32 offset;
    if (!b || !b->rebind_enabled || selector>=20) return false;
    if (selector<15) {
        if (!jcos_polaris_register_offset(b->plan.profile->pipeline.pipe,(PolarisDisplayRegister)selector,b->plan.bar.size,&offset)) return false;
    } else if (selector<18) {
        if (!jcos_polaris_witness_offset(b->plan.profile->pipeline.pipe,(PolarisPlaneWitnessRegister)(selector-15),b->plan.bar.size,&offset)) return false;
    } else {
        if (!b->location_mapped) return false;
        offset=selector==18 ? POLARIS_MC_VM_FB_LOCATION_BYTE : POLARIS_HDP_NONSURFACE_BASE_BYTE;
        return read_leaf(b,0x2000U,b->plan.page_count,offset,out);
    }
    u32 page=offset&~0xFFFU,slot=0;
    while (slot<b->plan.page_count && b->plan.page_offsets[slot]!=page) ++slot;
    return slot<b->plan.page_count && read_leaf(b,page,slot,offset,out);
}

bool polaris_mmio_enable_vtotal(PolarisMmioHold *h,u64 id,const u32 snapshot[POLARIS_VERTICAL_VALUES]){
 PolarisMmioBinding *b=rebind_binding(h,id);
 if(!b || !b->rebind_enabled || b->vtotal_enabled || b->dp_enabled || b->recovery_armed || b->rebind_next!=2 ||
  pci_assignment_state(b->assignment)!=PCI_ASSIGNMENT_ASSIGNED ||
  !jcos_polaris_vtotal_snapshot_admitted(snapshot,POLARIS_VERTICAL_VALUES))return false;
 b->vtotal_enabled=true;b->vtotal_next=0;return true;
}
bool polaris_mmio_vtotal_read(PolarisMmioHold *h,u64 id,u32 field,u32 *out){
 if(!out)return false;*out=0;PolarisMmioBinding *b=rebind_binding(h,id);u32 offset=0;
 if(!b || !b->rebind_enabled || !b->vtotal_enabled || field>=6)return false;
 if(field==3)return polaris_mmio_rebind_read(h,id,POLARIS_REG_CRTC_CONTROL,out);
 if(field==5)return polaris_mmio_rebind_read(h,id,15+POLARIS_WITNESS_FRAME_COUNT,out);
 if(field<3){if(!jcos_polaris_vertical_offset(field,b->plan.bar.size,&offset))return false;}
 else if(!jcos_polaris_timing_offset(5,b->plan.bar.size,&offset))return false;
 return read_leaf(b,b->plan.profile->access.rebind_page,0,offset,out);
}
bool polaris_mmio_vtotal_write(PolarisMmioHold *h,u64 id,u32 field,u32 value){
 PolarisMmioBinding *b=rebind_binding(h,id);
 if(!b || !b->rebind_enabled || !b->vtotal_enabled || b->vtotal_next>=3 ||
  display_direct_state()!=DISPLAY_LEASE_KERNEL ||
  (b->recovery_armed!=(pci_assignment_state(b->assignment)==PCI_ASSIGNMENT_QUARANTINED)) ||
  b->rebind_next!=(b->recovery_armed?0U:2U))return false;
 u32 expected=b->recovery_armed?(b->vtotal_next+2)%3:b->vtotal_next;
 u32 allowed=b->recovery_armed?b->plan.profile->pipeline.original_vertical[expected]:(b->vtotal_next<2?b->plan.profile->pipeline.target_vtotal:b->plan.profile->pipeline.vertical_control),offset=0;
 frame_t frame;vm_flags_t flags;
 if(field!=expected || value!=allowed || !jcos_polaris_vertical_offset(field,b->plan.bar.size,&offset) ||
  !vmm_query_page(b->map,b->virtual_base,&frame,&flags) || frame!=phys_to_frame(b->plan.bar.base+b->plan.profile->access.rebind_page) || flags!=(VM_DEVICE|VM_WRITE))return false;
 ++b->vtotal_next; /* Consume before store; quarantine/retention on ambiguity. */
 device_mmio_store32(b->virtual_base+(offset&0xFFFU),value);return true;
}

static bool dp_slot(PolarisMmioBinding *b,u32 *slot){
 for(u32 n=0;n<POLARIS_LINK_PAGES;++n)if(b->plan.profile->access.link_pages[n]==b->plan.profile->dp.page){*slot=b->plan.page_count+1+n;return true;}return false;
}
bool polaris_mmio_enable_dp(PolarisMmioHold *h,u64 id,const u32 snapshot[POLARIS_STREAM_VALUES]){
 PolarisMmioBinding *b=rebind_binding(h,id);u32 slot=0;
 if(!b || !b->rebind_enabled || b->vtotal_enabled || b->dp_enabled || b->recovery_armed || b->rebind_next!=2 ||
  b->link_mapped_pages!=POLARIS_LINK_PAGES || pci_assignment_state(b->assignment)!=PCI_ASSIGNMENT_ASSIGNED ||
  display_direct_state()!=DISPLAY_LEASE_KERNEL || !jcos_polaris_dp_snapshot_admitted(snapshot,POLARIS_STREAM_VALUES) || !dp_slot(b,&slot))return false;
 for(u32 i=0;i<10;++i)if(snapshot[86+i]!=b->plan.profile->dp.original[i%5])return false;
 u64 address=b->virtual_base+(u64)slot*VM_PAGE_SIZE;
 if(!vmm_set_writable(b->map,address,phys_to_frame(b->plan.bar.base+b->plan.profile->dp.page),VM_DEVICE,true))return false;
 b->dp_enabled=true;b->dp_next=0;b->dp_stream_valid=false;return true;
}
bool polaris_mmio_dp_read(PolarisMmioHold *h,u64 id,u32 field,u32 *out){
 if(!out)return false;*out=0;PolarisMmioBinding *b=rebind_binding(h,id);u32 offset=0,slot=0;
 if(!b || !b->dp_enabled || field>=7)return false;
 if(field==5)return polaris_mmio_rebind_read(h,id,POLARIS_REG_CRTC_CONTROL,out);
 if(field==6)return polaris_mmio_rebind_read(h,id,15+POLARIS_WITNESS_FRAME_COUNT,out);
 if(!jcos_polaris_stream_offset(field,b->plan.bar.size,&offset))return false;
 if(field>=3)return read_leaf(b,b->plan.profile->access.rebind_page,0,offset,out);
 bool ok=dp_slot(b,&slot) && read_leaf(b,b->plan.profile->dp.page,slot,offset,out);
 if(!field){b->dp_stream_valid=ok && jcos_polaris_dp_stream_known(*out);b->dp_stream_word=*out;}
 return ok;
}
bool polaris_mmio_dp_write(PolarisMmioHold *h,u64 id,u32 field,u32 value){
 PolarisMmioBinding *b=rebind_binding(h,id);u32 slot=0,offset=0;frame_t frame;vm_flags_t flags;
 if(!b || !b->dp_enabled || b->dp_next>=5 || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
  b->rebind_next!=(b->recovery_armed?0U:2U) ||
  (b->recovery_armed!=(pci_assignment_state(b->assignment)==PCI_ASSIGNMENT_QUARANTINED)) || !dp_slot(b,&slot))return false;
 static const u32 fields[5]={0,1,2,1,0};
 u32 expected=b->dp_next==1?1:b->dp_next==2?b->plan.profile->dp.original[2]|POLARIS_STREAM_DIG_START_MASK:0;
 if(!field){
  if(!b->dp_stream_valid || !jcos_polaris_dp_stream_known(b->dp_stream_word))return false;
  if(b->dp_next==4 && (b->dp_stream_word&~POLARIS_DP_KEEPOUT_MASK)!=0x200U)return false;
  expected=b->dp_next?b->dp_stream_word|1U:b->dp_stream_word&~1U;
 }
 if(field!=fields[b->dp_next] || value!=expected ||
  !jcos_polaris_stream_offset(field,b->plan.bar.size,&offset) ||
  !vmm_query_page(b->map,b->virtual_base+(u64)slot*VM_PAGE_SIZE,&frame,&flags) ||
  frame!=phys_to_frame(b->plan.bar.base+b->plan.profile->dp.page) || flags!=(VM_DEVICE|VM_WRITE))return false;
 ++b->dp_next;if(!field)b->dp_stream_valid=false; /* Consume word and store before effect;no replay. */
 device_mmio_store32(b->virtual_base+(u64)slot*VM_PAGE_SIZE+(offset&0xFFFU),value);return true;
}
