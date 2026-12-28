#include "scanout_binding.h"
#include "lib.h"

static ScanoutBinding *bindings[SCANOUT_BINDING_LIMIT];
static bool registered(const ScanoutBinding *b){
    if(!b)return false;
    for(u32 n=0;n<SCANOUT_BINDING_LIMIT;++n)if(bindings[n]==b)return true;
    return false;
}
static bool pages(u64 base,u64 bytes){
    return base && bytes && !(base&4095ULL) && !(bytes&4095ULL) && base<=~0ULL-bytes;
}
static bool translation_valid(const ScanoutTranslation *t){
    if(!t || !pages(t->cpu_base,t->bytes) || !pages(t->gpu_base,t->bytes) ||
        !pages(t->window_cpu_base,t->window_bytes) || !pages(t->window_gpu_base,t->window_bytes) ||
        t->cpu_base<t->window_cpu_base || t->gpu_base<t->window_gpu_base)return false;
    u64 offset=t->cpu_base-t->window_cpu_base;
    return offset==t->gpu_base-t->window_gpu_base && offset<=t->window_bytes && t->bytes<=t->window_bytes-offset;
}
static bool same_translation(const ScanoutTranslation *a,const ScanoutTranslation *b){
    return a && b && a->cpu_base==b->cpu_base && a->gpu_base==b->gpu_base && a->bytes==b->bytes &&
        a->window_cpu_base==b->window_cpu_base && a->window_gpu_base==b->window_gpu_base && a->window_bytes==b->window_bytes;
}
static bool same_device(const PciDevice *a,const PciDevice *b){
    return a && b && a->address.bus==b->address.bus && a->address.device==b->address.device &&
        a->address.function==b->address.function && a->vendor_id==b->vendor_id && a->device_id==b->device_id &&
        a->revision==b->revision && a->class_code==b->class_code && a->subclass==b->subclass && a->prog_if==b->prog_if;
}
bool scanout_binding_valid(const ScanoutBinding *b){
    if(!registered(b) || b->self!=b || !b->child_pinned || !b->owner ||
        !scanout_memory_backing_valid(b->backing) || b->backing->arena.origin!=SCANOUT_MEMORY_IMPORTED ||
        !b->backing->device_pin || !pci_assignment_valid(b->assignment))return false;
    DeviceResource *r=pci_assignment_resource(b->assignment);
    return r && r->id==b->assignment_id && b->owner==pci_assignment_owner_process_id(b->assignment) &&
        pci_assignment_child_count(b->assignment) && same_device(&b->device,pci_assignment_device(b->assignment)) &&
        same_device(&b->device,pci_assignment_enumerated_device(b->assignment)) &&
        b->backing->arena.id==b->arena_id && b->backing->block==b->block &&
        translation_valid(&b->translation) && b->translation.cpu_base==b->backing->physical_base &&
        b->translation.bytes==b->backing->bytes;
}
bool scanout_binding_import(ScanoutBinding *b,ScanoutMemoryBacking *backing,PciAssignment *a,
    Process *owner,CapabilityHandle cap,const ScanoutTranslation *t){
    if(!b || registered(b) || !scanout_memory_backing_valid(backing) ||
        backing->arena.origin!=SCANOUT_MEMORY_IMPORTED || !backing->device_pin || backing->arena.closed ||
        !translation_valid(t) || t->cpu_base!=backing->physical_base || t->bytes!=backing->bytes ||
        !pci_assignment_authorized(a,owner,cap))return false;
    u32 slot=SCANOUT_BINDING_LIMIT;
    for(u32 n=0;n<SCANOUT_BINDING_LIMIT;++n){
        if(bindings[n] && bindings[n]->backing==backing)return false;
        if(!bindings[n] && slot==SCANOUT_BINDING_LIMIT)slot=n;
    }
    if(slot==SCANOUT_BINDING_LIMIT)return false;
    /* Refuse aliased output storage before examining or modifying its bytes. */
    usize at=(usize)b,base=(usize)backing,assignment=(usize)a,source=(usize)t;
    if(at>~(usize)0-sizeof(*b) || base>~(usize)0-sizeof(*backing) ||
        assignment>~(usize)0-sizeof(*a) || source>~(usize)0-sizeof(*t) ||
        (at<base+sizeof(*backing) && base<at+sizeof(*b)) ||
        (at<assignment+sizeof(*a) && assignment<at+sizeof(*b)) ||
        (at<source+sizeof(*t) && source<at+sizeof(*b)))return false;
    for(usize n=0;n<sizeof(*b);++n)if(((const u8*)b)[n])return false;
    const PciDevice *device=pci_assignment_enumerated_device(a);
    DeviceResource *resource=pci_assignment_resource(a);
    if(!device || !resource || !resource->id || !same_device(device,pci_assignment_device(a)))return false;
    /* All refusals precede the permanent child pin. Publication cannot fail
     * afterwards under the caller's serialization contract. */
    u64 id=resource->id,pid=pci_assignment_owner_process_id(a);
    if(!pid || !pci_assignment_child_acquire(a,owner,cap))return false;
    b->self=b;b->backing=backing;b->assignment=a;b->assignment_id=id;b->owner=pid;
    b->arena_id=backing->arena.id;b->block=backing->block;
    k_memcpy(&b->device,device,sizeof(*device));k_memcpy(&b->translation,t,sizeof(*t));
    b->child_pinned=true;bindings[slot]=b;return true;
}
bool scanout_binding_matches(const ScanoutBinding *b,const ScanoutMemoryBacking *backing,const ScanoutTranslation *t){
    return scanout_binding_valid(b) && b->backing==backing && same_translation(&b->translation,t);
}
bool scanout_binding_admitted(const ScanoutBinding *b,bool recovery){
    if(!scanout_binding_valid(b) || b->closed || b->backing->arena.closed)return false;
    PciAssignmentState state=pci_assignment_state(b->assignment);
    return state==(recovery ? PCI_ASSIGNMENT_QUARANTINED : PCI_ASSIGNMENT_ASSIGNED);
}
bool scanout_binding_close(ScanoutBinding *b){
    if(!registered(b) || b->self!=b)return false;
    /* Close even if external identity was lost. Keep every retained record and
     * pin; a failed validation must never become an implicit release. */
    b->closed=true;return true;
}
