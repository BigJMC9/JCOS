#include "polaris_vm.h"
#include "lib.h"
#include "polaris_profile.h"

bool polaris_vm_offset(u32 field,u64 bytes,u32 *out){
    if(!out)return false;
    *out=0;
    if(field>=POLARIS_VM_FIELDS)return false;
    /* GMC8 VMID bases 8..15 precede 0..7: do not assume one linear bank. */
    static const u32 dwords[POLARIS_VM_FIELDS]={
        0x500,0x504,0x505,0x557,0x55F,0x80D,0x80E,0x80F,0x546,
        0x54F,0x550,0x551,0x552,0x553,0x554,0x555,0x556,
        0x50E,0x50F,0x510,0x511,0x512,0x513,0x514,0x515
    };
    u32 offset=dwords[field]*4U;
    if(offset+4ULL>bytes)return false;
    *out=offset;return true;
}
bool polaris_vm_prefix(const u32 *s){
    if(!s || s[0]!=polaris_profile_qualified()->pipeline.crtc_control)return false;
    for(u32 i=1;i<6;++i)if(s[i]==~0U || (s[i]&0x1010001U))return false;
    return true;
}
bool polaris_vm_memory_prefix(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,bool second){
    if(!v)return false;
    u32 s[POLARIS_MEMORY_SAMPLES];
    for(u32 f=0;f<POLARIS_MEMORY_FIELDS;++f){
        s[f]=v[6+f];s[4+f]=second?v[6+POLARIS_VM_SAMPLE_FIELDS+f]:s[f];
    }
    PolarisMemoryMap m;return polaris_memory_map_decode(boot,bar,s,&m);
}
bool polaris_vm_decode(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,PolarisVmObservation *out){
    if(!out)return false;
    k_memset(out,0,sizeof(*out));
    if(!v || !polaris_vm_prefix(v) || !polaris_vm_memory_prefix(boot,bar,v,true))return false;
    for(u32 i=0;i<POLARIS_VM_LOADS;++i)if(v[i]==~0U)return false;
    for(u32 i=0;i<6;++i)if(v[i]!=v[POLARIS_VM_LOADS-6+i])return false;
    for(u32 f=0;f<POLARIS_VM_FIELDS;++f)
        if(v[10+f]!=v[10+POLARIS_VM_SAMPLE_FIELDS+f])return false;
    u32 m[POLARIS_MEMORY_SAMPLES];
    for(u32 f=0;f<4;++f){m[f]=v[6+f];m[f+4]=v[6+POLARIS_VM_SAMPLE_FIELDS+f];}
    if(!polaris_memory_map_decode(boot,bar,m,&out->memory))return false;
    for(u32 f=0;f<POLARIS_VM_FIELDS;++f)out->raw[f]=v[10+f];
    return true;
}
