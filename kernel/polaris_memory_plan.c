#include "polaris_memory_plan.h"
#include "lib.h"

static bool disjoint(const void *a,usize an,const void *b,usize bn){
    usize x=(usize)a,y=(usize)b;
    return a && b && x<=~(usize)0-an && y<=~(usize)0-bn && (x+an<=y || y+bn<=x);
}
static bool same_memory(const PolarisMemoryMap *a,const PolarisMemoryMap *b){
    return a->installed_bytes==b->installed_bytes && a->gpu_start==b->gpu_start &&
        a->gpu_end==b->gpu_end && a->hdp_start==b->hdp_start &&
        a->aperture_cpu==b->aperture_cpu && a->aperture_bytes==b->aperture_bytes &&
        a->gop_offset==b->gop_offset && a->gop_bytes==b->gop_bytes &&
        a->raw_fb_offset==b->raw_fb_offset && !a->reserved && !b->reserved;
}
static bool add(PolarisMemoryPlan *p,u64 offset,u64 bytes,u32 source){
    if(!bytes)return true;
    u64 size=p->memory.installed_bytes;
    if(!source || offset>=size || bytes>size-offset || p->source_count>=POLARIS_MEMORY_PLAN_RANGES)return false;
    u64 end=(offset+bytes+4095ULL)&~4095ULL;
    if(end>size)return false;
    offset&=~4095ULL;
    u32 at=p->exclusion_count++;
    while(at && p->excluded[at-1].offset>offset){
        k_memcpy(&p->excluded[at],&p->excluded[at-1],sizeof(p->excluded[at]));--at;
    }
    p->excluded[at]=(PolarisMemoryPlanRange){offset,end-offset,source,0};
    ++p->source_count;return true;
}
static void gap(PolarisMemoryPlan *p,u64 start,u64 end){
    start=(start+POLARIS_CANDIDATE_ALIGNMENT-1)&~(POLARIS_CANDIDATE_ALIGNMENT-1);
    if(start<end && end-start>p->candidate_bytes){p->candidate_offset=start;p->candidate_bytes=end-start;}
}
bool polaris_memory_plan_build(const BootInfo *boot,const BootDisplayBar *bar,
    const u32 *reservation,const u32 *surfaces,const u32 *engines,
    const u64 *rom,u32 rom_bytes,PolarisMemoryPlan *out){
    if(!out)return false;
    if((boot && !disjoint(out,sizeof(*out),boot,sizeof(*boot))) ||
       (bar && !disjoint(out,sizeof(*out),bar,sizeof(*bar))) ||
       (reservation && !disjoint(out,sizeof(*out),reservation,POLARIS_RESERVATION_LOADS*sizeof(u32))) ||
       (surfaces && !disjoint(out,sizeof(*out),surfaces,POLARIS_SURFACE_LOADS*sizeof(u32))) ||
       (engines && !disjoint(out,sizeof(*out),engines,POLARIS_ENGINE_LOADS*sizeof(u32))) ||
       (rom && !disjoint(out,sizeof(*out),rom,POLARIS_ROM_MEMORY_WORDS*sizeof(u64))))return false;
    k_memset(out,0,sizeof(*out));
    PolarisReservationPlan declared;PolarisSurfacesObservation display;PolarisEngineObservation engine;
    if(!polaris_reservation_decode(boot,bar,reservation,rom,rom_bytes,&declared) ||
       !polaris_surfaces_decode(boot,bar,surfaces,&display) ||
       !polaris_engine_decode(boot,bar,engines,&engine) ||
       !same_memory(&declared.memory,&display.memory) || !same_memory(&declared.memory,&engine.vm.memory))return false;
    for(u32 pipe=0;pipe<6;++pipe)
        if(reservation[pipe]!=surfaces[pipe] || surfaces[pipe]!=engines[pipe])return false;
    PolarisMemoryPlan p;k_memset(&p,0,sizeof(p));k_memcpy(&p.memory,&declared.memory,sizeof(p.memory));
    p.blockers=POLARIS_PLAN_NO_OWNERSHIP|POLARIS_PLAN_NO_COMPLETION|
        POLARIS_PLAN_OTHER_CLIENTS|POLARIS_PLAN_SEPARATE_OBSERVATIONS;
    p.driver_offset=declared.driver_offset;p.driver_bytes=declared.driver_request_bytes;p.driver_rule=declared.driver_rule;
    if(p.driver_bytes)p.blockers|=POLARIS_PLAN_SCRATCH_UNPLACED;
    p.unresolved_pipes=display.unresolved_mask;
    if(p.unresolved_pipes)p.blockers|=POLARIS_PLAN_UNRESOLVED_SURFACES;
    p.engine_flags[0]=engine.flags[0];p.engine_flags[1]=engine.flags[1];p.engine_changed_mask=engine.changed_mask;
    const u32 observed=POLARIS_ENGINE_GFX_IDLE|POLARIS_ENGINE_SDMA_IDLE|POLARIS_ENGINE_GFX_HALTED|
        POLARIS_ENGINE_MEC_HALTED|POLARIS_ENGINE_SDMA0_HALTED|POLARIS_ENGINE_SDMA1_HALTED|POLARIS_ENGINE_RLC_DISABLED;
    if(p.engine_flags[0]!=observed || p.engine_flags[1]!=observed || p.engine_changed_mask)p.blockers|=POLARIS_PLAN_ENGINE_STATE;
    if(!add(&p,0,declared.low_reserved_bytes,POLARIS_PLAN_LOW_SOURCE) ||
       !add(&p,declared.firmware_offset,declared.firmware_bytes,POLARIS_PLAN_FIRMWARE_SOURCE) ||
       !add(&p,p.driver_offset,p.driver_bytes,POLARIS_PLAN_DRIVER_SOURCE))return false;
    for(u32 pipe=0;pipe<6;++pipe){
        const PolarisSurfaceRange *ranges[]={&display.pipes[pipe].primary,&display.pipes[pipe].secondary,&display.pipes[pipe].cursor};
        for(u32 kind=0;kind<3;++kind)
            if(ranges[kind]->present && !add(&p,ranges[kind]->offset,ranges[kind]->bytes,POLARIS_PLAN_SURFACE_SOURCE(pipe,kind)))return false;
    }
    u32 used=0;
    for(u32 i=0;i<p.exclusion_count;++i){
        PolarisMemoryPlanRange *next=&p.excluded[i];
        if(used && next->offset<=p.excluded[used-1].offset+p.excluded[used-1].bytes){
            PolarisMemoryPlanRange *last=&p.excluded[used-1];u64 end=next->offset+next->bytes;
            if(end>last->offset+last->bytes)last->bytes=end-last->offset;
            last->sources|=next->sources;
        }else{k_memcpy(&p.excluded[used++],next,sizeof(*next));}
    }
    p.exclusion_count=used;
    k_memset(p.excluded+used,0,(POLARIS_MEMORY_PLAN_RANGES-used)*sizeof(*p.excluded));
    if(!(p.blockers&(POLARIS_PLAN_UNRESOLVED_SURFACES|POLARIS_PLAN_ENGINE_STATE))){
        u64 start=0,end=p.memory.aperture_bytes;
        for(u32 i=0;i<used && start<end;++i){
            PolarisMemoryPlanRange *x=&p.excluded[i];
            if(x->offset>=end)break;
            gap(&p,start,x->offset);start=x->offset+x->bytes;
        }
        gap(&p,start,end);
    }
    k_memcpy(out,&p,sizeof(p));return true;
}
