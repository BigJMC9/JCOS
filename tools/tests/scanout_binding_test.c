/* Production assignment/resource/binding/retained-memory implementations.
 * Host doubles supply process/capability lookup, IRQ masking and enumeration.
 * All addresses are synthetic; there is no device or physical-memory IO. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/scanout_binding.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"scanout binding line%d: %s\n",__LINE__,#x);exit(1);}}while(0)
static Process owner={.id=17,.kernel=true,.initialized=true};
static PciDevice devices[2]={
    {.address={1,0,0},.vendor_id=0x1002,.device_id=0x67DF,.revision=0xEF,.class_code=3},
    {.address={3,0,0},.vendor_id=0x10DE,.device_id=0x1C82,.revision=0xA1,.class_code=3}};
static DeviceResource *caps[64];
void interrupts_disable(void){}
void interrupts_enable(void){}
Process *process_kernel(void){return &owner;}
bool process_storage_in_use(const Process *p){return p==&owner;}
CapabilityTable *process_capabilities(Process *p){return p==&owner ? &owner.capabilities : 0;}
u32 pci_device_count(void){return 2;}
const PciDevice *pci_device(u32 n){return n<2 ? &devices[n] : 0;}
bool pci_device_is_enumerated(const PciDevice *p){return p==&devices[0] || p==&devices[1];}
bool capability_insert(CapabilityTable *t,void *p,CapabilityType kind,CapabilityRights rights,CapabilityHandle *out){
    CHECK(t==&owner.capabilities && kind==CAPABILITY_TYPE_DEVICE_RESOURCE && rights==CAPABILITY_RIGHT_MANAGE);
    for(u32 n=1;n<64;++n)if(!caps[n]){caps[n]=p;++caps[n]->capability_refs;*out=n;return true;}return false;
}
bool capability_lookup_rights(const CapabilityTable *t,CapabilityHandle h,CapabilityType kind,CapabilityRights rights,void **out){
    *out=0;if(t!=&owner.capabilities || h>=64 || !caps[h] || kind!=CAPABILITY_TYPE_DEVICE_RESOURCE || rights!=CAPABILITY_RIGHT_MANAGE)return false;
    *out=caps[h];return true;
}
static void revoke(CapabilityHandle h){CHECK(h<64 && caps[h] && caps[h]->capability_refs);--caps[h]->capability_refs;caps[h]=0;}
static ScanoutMemoryBacking backing,other,owned,more[32];
static ScanoutBinding binding,unused,copy,full[32];
static PciAssignment assignment,second;
static const ScanoutTranslation golden={0x50000000,0xF400000000,0x300000,0x50000000,0xF400000000,0x10000000};
static bool empty(const void *p,size_t bytes){const unsigned char *b=p;for(size_t n=0;n<bytes;++n)if(b[n])return false;return true;}
int main(void){
    CapabilityHandle cap,second_cap;
    CHECK(pci_assignment_create(&assignment,&devices[0]));
    CHECK(pci_assignment_claim_supervised(&assignment,&cap));
    CHECK(pci_assignment_create(&second,&devices[1]));
    CHECK(pci_assignment_claim_supervised(&second,&second_cap));
    CHECK(scanout_memory_backing_init(&backing,golden.cpu_base,golden.bytes,true));
    CHECK(scanout_memory_backing_init(&other,golden.cpu_base,golden.bytes,true));
    CHECK(scanout_memory_backing_init_owned(&owned,golden.cpu_base,golden.bytes,true));
    CHECK(!scanout_binding_import(&unused,&owned,&assignment,&owner,cap,&golden));
    CHECK(empty(&unused,sizeof(unused)) && !pci_assignment_child_count(&assignment));
    CHECK(scanout_memory_backing_release(&owned));
    CHECK(!scanout_binding_valid(0) && !scanout_binding_valid((const ScanoutBinding*)1));
    CHECK(!scanout_binding_close(0) && !scanout_binding_close(&unused));
    CHECK(!scanout_binding_import(&unused,&backing,&assignment,&owner,0,&golden));
    CHECK(!scanout_binding_import(&unused,&backing,&assignment,&owner,second_cap,&golden));
    CHECK(!scanout_binding_import(&unused,&backing,&assignment,0,cap,&golden));
    CHECK(!scanout_binding_import(&unused,&backing,&assignment,&owner,cap,0));
    CHECK(!scanout_binding_import((ScanoutBinding*)&backing,&backing,&assignment,&owner,cap,&golden));
    CHECK(!scanout_binding_import((ScanoutBinding*)&assignment,&backing,&assignment,&owner,cap,&golden));
    for(u32 n=0;n<16;++n){
        ScanoutTranslation t=golden;
        switch(n){
        case 0:t.cpu_base=0;break;case 1:t.gpu_base=0;break;
        case 2:++t.cpu_base;break;case 3:++t.gpu_base;break;
        case 4:--t.bytes;break;case 5:t.bytes=0;break;
        case 6:t.cpu_base=~4095ULL;break;case 7:t.gpu_base=~4095ULL;break;
        case 8:t.window_cpu_base=~4095ULL;break;case 9:t.window_gpu_base=~4095ULL;break;
        case 10:t.window_bytes=0;break;case 11:--t.window_bytes;break;
        case 12:t.window_bytes=4096;break;case 13:t.window_gpu_base-=4096;break;
        case 14:t.bytes-=4096;break;case 15:t.cpu_base+=4096;t.gpu_base+=4096;break;
        }
        CHECK(!scanout_binding_import(&unused,&backing,&assignment,&owner,cap,&t));
        CHECK(empty(&unused,sizeof(unused)) && !pci_assignment_child_count(&assignment));
    }
    /* Refusal at the actual assignment child limit leaves no publication/pin. */
    for(u32 n=0;n<PCI_ASSIGNMENT_CHILD_RESOURCE_LIMIT;++n)CHECK(pci_assignment_child_acquire(&assignment,&owner,cap));
    CHECK(!scanout_binding_import(&unused,&backing,&assignment,&owner,cap,&golden));
    CHECK(empty(&unused,sizeof(unused)) && pci_assignment_child_count(&assignment)==32);
    for(u32 n=0;n<32;++n)CHECK(pci_assignment_child_release(&assignment,owner.id));
    CHECK(scanout_binding_import(&binding,&backing,&assignment,&owner,cap,&golden));
    CHECK(scanout_binding_valid(&binding) && scanout_binding_matches(&binding,&backing,&golden));
    CHECK(scanout_binding_admitted(&binding,false) && !scanout_binding_admitted(&binding,true));
    CHECK(pci_assignment_child_count(&assignment)==1);
    CHECK(!scanout_binding_import(&unused,&backing,&second,&owner,second_cap,&golden));
    CHECK(!scanout_binding_import(&binding,&other,&assignment,&owner,cap,&golden));
    CHECK(!scanout_binding_matches(&binding,&other,&golden));
    ScanoutTranslation changed=golden;changed.window_bytes-=4096;
    CHECK(!scanout_binding_matches(&binding,&backing,&changed));
    memcpy(&copy,&binding,sizeof(copy));CHECK(!scanout_binding_valid(&copy) && !scanout_binding_close(&copy));
    u64 saved=assignment.resource.id;++assignment.resource.id;
    CHECK(!scanout_binding_valid(&binding) && !scanout_binding_admitted(&binding,false));assignment.resource.id=saved;
    ++devices[0].revision;CHECK(!scanout_binding_valid(&binding));--devices[0].revision;
    ++assignment.owner_process_id;CHECK(!scanout_binding_valid(&binding));--assignment.owner_process_id;
    ++binding.block;CHECK(!scanout_binding_valid(&binding));--binding.block;
    CHECK(scanout_binding_valid(&binding));
    ScanoutMemoryCpuLease lease={0};
    CHECK(scanout_memory_cpu_acquire(&backing,golden.cpu_base,4096,true,99,&lease));
    CHECK(pci_assignment_force_quarantine(&assignment,owner.id));
    CHECK(scanout_binding_valid(&binding) && !scanout_binding_admitted(&binding,false) && scanout_binding_admitted(&binding,true));
    revoke(cap);
    CHECK(scanout_binding_valid(&binding) && scanout_binding_admitted(&binding,true));
    CHECK(scanout_memory_cpu_release(&lease,99));
    ScanoutMemoryView v;CHECK(scanout_memory_lookup(&backing.arena,backing.block,&v) && !v.cpu_pins && v.device_pins==1);
    CHECK(!pci_assignment_complete_quarantine(&assignment,owner.id));
    CHECK(!pci_assignment_reset_complete(&assignment,owner.id) && !pci_assignment_destroy(&assignment));
    CHECK(scanout_binding_close(&binding) && scanout_binding_close(&binding));
    CHECK(scanout_binding_valid(&binding) && !scanout_binding_admitted(&binding,true));
    CHECK(pci_assignment_child_count(&assignment)==1 && assignment.resource.capability_refs==0);
    CHECK(!scanout_binding_import(&unused,&backing,&second,&owner,second_cap,&golden));
    /* Fill the retained registry against another real assignment. */
    for(u32 n=0;n<32;++n){
        CHECK(scanout_memory_backing_init(&more[n],golden.cpu_base,golden.bytes,true));
        bool ok=scanout_binding_import(&full[n],&more[n],&second,&owner,second_cap,&golden);
        CHECK(ok==(n<SCANOUT_BINDING_LIMIT-1));
    }
    CHECK(pci_assignment_child_count(&second)==31 && empty(&full[31],sizeof(full[31])));
    CHECK(!scanout_memory_free(&backing.arena,backing.block));
    puts("PASS: real assignment child lifetime; exact generation/device/backing/translation; malformed/overflow/copy/capability refusals; quarantine and revocation retain identity; CPU drain cannot reset/release; permanent close and registry bounds; synthetic addresses, no hardware.");
    return 0;
}
