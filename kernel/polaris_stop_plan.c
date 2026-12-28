#include "polaris_stop_plan.h"
#include "lib.h"
_Static_assert(POLARIS_STOP_FIELDS==POLARIS_SURFACE_FIELDS,"Stop proposal surface layout");
static bool disjoint(const void *a,usize an,const void *b,usize bn){
    usize x=(usize)a,y=(usize)b;
    return a && b && x<=~(usize)0-an && y<=~(usize)0-bn && (x+an<=y || y+bn<=x);
}
bool polaris_stop_plan_build(const PolarisHardwareProfile *p,const BootInfo *boot,const BootDisplayBar *bar,
    const u32 *words,const u64 *rom,u32 bytes,PolarisStopPlan *out){
    if(!out || (p && !disjoint(out,sizeof(*out),p,sizeof(*p))) ||
       (boot && !disjoint(out,sizeof(*out),boot,sizeof(*boot))) ||
       (bar && !disjoint(out,sizeof(*out),bar,sizeof(*bar))) ||
       (words && !disjoint(out,sizeof(*out),words,POLARIS_INVENTORY_LOADS*sizeof(u32))) ||
       (rom && !disjoint(out,sizeof(*out),rom,POLARIS_ROM_MEMORY_WORDS*sizeof(u64))))return false;
    k_memset(out,0,sizeof(*out));PolarisMemoryPlan memory;
    if(!polaris_profile_valid(p) || !boot || !bar || boot->framebuffer_base!=p->surface.cpu_base ||
       boot->framebuffer_size!=p->surface.bytes || bar->base!=p->surface.cpu_base ||
       bar->size!=0x10000000ULL || !polaris_inventory_decode(boot,bar,words,rom,bytes,&memory) ||
       memory.unresolved_pipes!=p->stop.target_mask || memory.candidate_bytes)return false;
    const u32 *first=words+6+39,*second=first+POLARIS_INVENTORY_SAMPLE;
    for(u32 pipe=0;pipe<6;++pipe){
        const u32 *v=first+pipe*POLARIS_SURFACE_FIELDS;
        for(u32 f=0;f<POLARIS_SURFACE_FIELDS;++f)if(v[f]!=second[pipe*POLARIS_SURFACE_FIELDS+f])return false;
        if(v[POLARIS_SURFACE_CURSOR_CONTROL]&1U)return false;
        u32 crtc=pipe==p->pipeline.pipe?p->pipeline.crtc_control:p->stop.stopped_crtc;
        if(v[POLARIS_REG_CRTC_CONTROL]!=crtc || words[pipe]!=crtc || words[336+pipe]!=crtc)return false;
        if(v[POLARIS_REG_GRPH_ENABLE]!=1U)return false;
    }
    const u32 *v=first+p->pipeline.pipe*POLARIS_SURFACE_FIELDS;
    if(v[POLARIS_REG_GRPH_CONTROL]!=p->surface.grph_control ||
       ((u64)v[POLARIS_REG_PRIMARY_HIGH]<<32 | v[POLARIS_REG_PRIMARY_LOW])!=p->surface.gpu_address ||
       v[POLARIS_REG_PITCH]!=p->surface.stride || v[POLARIS_REG_X_END]!=p->surface.width ||
       v[POLARIS_REG_Y_END]!=p->surface.height || v[POLARIS_REG_OFFSET_X] || v[POLARIS_REG_OFFSET_Y] ||
       v[POLARIS_REG_X_START] || v[POLARIS_REG_Y_START])return false;
    out->version=POLARIS_STOP_PLAN_VERSION;out->profile_id=p->id;out->dce_version=p->dce_version;
    out->active_pipe=p->pipeline.pipe;out->target_mask=p->stop.target_mask;
    out->source_crc=polaris_inventory_crc(words);out->requirements=POLARIS_STOP_REQUIREMENTS;
    out->memory_blockers=memory.blockers;k_memcpy(out->expected,first,sizeof(out->expected));return true;
}
