#include "polaris_engine.h"
#include "lib.h"

bool polaris_engine_offset(u32 field,u64 bytes,u32 *out){
    if(!out)return false;*out=0;
    static const u32 dwords[POLARIS_ENGINE_FIELDS]={0x2004,0x2002,0x21B6,0x208D,0xEC00,0x393,0x3412,0x3612};
    if(field>=POLARIS_ENGINE_FIELDS || dwords[field]*4ULL+4ULL>bytes)return false;
    *out=dwords[field]*4U;return true;
}
bool polaris_engine_page(u32 index,u32 *out){
    if(!out)return false;*out=0;
    static const u32 pages[POLARIS_ENGINE_PAGES]={0,0x8000,0xD000,0x3B000};
    if(index>=POLARIS_ENGINE_PAGES)return false;
    *out=pages[index];return true;
}
bool polaris_engine_memory_prefix(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,bool second){
    if(!v)return false;
    u32 m[POLARIS_MEMORY_SAMPLES];
    for(u32 f=0;f<4;++f){m[f]=v[6+f];m[f+4]=second?v[6+POLARIS_ENGINE_SAMPLE_FIELDS+f]:m[f];}
    PolarisMemoryMap out;return polaris_memory_map_decode(boot,bar,m,&out);
}
bool polaris_engine_vm_prefix(const u32 *v,bool second){
    if(!v)return false;
    const u32 *s=v+10+(second?POLARIS_ENGINE_SAMPLE_FIELDS:0U);
    for(u32 f=0;f<POLARIS_VM_FIELDS;++f)
        if(s[f]==~0U || (second && s[f]!=v[10+f]))return false;
    if((s[POLARIS_VM_CONTEXT0_CONTROL]|s[POLARIS_VM_CONTEXT1_CONTROL])&1U)return false;
    for(u32 f=POLARIS_VM_BASE0;f<POLARIS_VM_FIELDS;++f)if(s[f])return false;
    return true;
}
static u32 snapshot_flags(const u32 *s){
    u32 flags=0;
    if(!(s[0]&0x80000000U) && s[1]==8U)flags|=POLARIS_ENGINE_GFX_IDLE;
    if(!(s[5]&0x60U))flags|=POLARIS_ENGINE_SDMA_IDLE;
    if((s[2]&0x15000000U)==0x15000000U)flags|=POLARIS_ENGINE_GFX_HALTED;
    if((s[3]&0x50000000U)==0x50000000U)flags|=POLARIS_ENGINE_MEC_HALTED;
    if(s[6]&1U)flags|=POLARIS_ENGINE_SDMA0_HALTED;
    if(s[7]&1U)flags|=POLARIS_ENGINE_SDMA1_HALTED;
    if(!(s[4]&1U))flags|=POLARIS_ENGINE_RLC_DISABLED;
    return flags;
}
bool polaris_engine_decode(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,PolarisEngineObservation *out){
    if(!out)return false;k_memset(out,0,sizeof(*out));
    if(!v || !polaris_engine_vm_prefix(v,false) || !polaris_engine_vm_prefix(v,true))return false;
    for(u32 i=0;i<POLARIS_ENGINE_LOADS;++i)if(v[i]==~0U)return false;
    u32 vm[POLARIS_VM_LOADS];
    for(u32 i=0;i<6;++i){vm[i]=v[i];vm[64+i]=v[POLARIS_ENGINE_LOADS-6+i];}
    for(u32 sample=0;sample<2;++sample)
        for(u32 f=0;f<POLARIS_VM_SAMPLE_FIELDS;++f)vm[6+sample*POLARIS_VM_SAMPLE_FIELDS+f]=v[6+sample*POLARIS_ENGINE_SAMPLE_FIELDS+f];
    if(!polaris_vm_decode(boot,bar,vm,&out->vm))return false;
    for(u32 sample=0;sample<2;++sample){
        for(u32 f=0;f<POLARIS_ENGINE_FIELDS;++f){
            out->raw[sample][f]=v[6+sample*POLARIS_ENGINE_SAMPLE_FIELDS+POLARIS_VM_SAMPLE_FIELDS+f];
            if(sample && out->raw[0][f]!=out->raw[1][f])out->changed_mask|=1U<<f;
        }
        out->flags[sample]=snapshot_flags(out->raw[sample]);
    }
    return true;
}
