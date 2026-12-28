#include "amd_polaris_stop.h"
static int disjoint(const void *a,JcosU64 an,const void *b,JcosU64 bn){
    JcosU64 x=(JcosU64)a,y=(JcosU64)b;
    return a && b && x<=~0ULL-an && y<=~0ULL-bn && (x+an<=y || y+bn<=x);
}
static int valid(const PolarisStopPlan *p){
    if(p->version!=POLARIS_STOP_PLAN_VERSION || !p->profile_id || p->dce_version!=112 || p->active_pipe>=6 ||
       (p->target_mask&~63U) || (p->target_mask&(1U<<p->active_pipe)) || p->requirements!=POLARIS_STOP_REQUIREMENTS ||
       (p->memory_blockers&59U)!=59U || (p->memory_blockers&~127U))return 0;
    JcosU32 targets=0;
    for(JcosU32 pipe=0;pipe<6;++pipe){
        JcosU32 enabled=p->expected[pipe][0]&(POLARIS_CRTC_MASTER_EN_MASK|POLARIS_CRTC_CURRENT_MASTER_EN_STATE_MASK);
        if(enabled!=(pipe==p->active_pipe?(POLARIS_CRTC_MASTER_EN_MASK|POLARIS_CRTC_CURRENT_MASTER_EN_STATE_MASK):0) ||
           p->expected[pipe][3]!=1 || (p->expected[pipe][17]&1U))return 0;
        targets+=(p->target_mask>>pipe)&1U;
    }
    return targets==4;
}
static int read_equal(const PolarisStopModelIo *io,PolarisStopModelState *s,JcosU32 pipe,JcosU32 field,JcosU32 expected){
    JcosU32 value=~0U;
    if(!io->admit(io->context))return 0;
    ++s->reads;
    return io->read(io->context,pipe,field,&value) && value==expected;
}
static int update_idle(const PolarisStopModelIo *io,PolarisStopModelState *s,JcosU32 pipe){
    JcosU32 value=~0U;
    if(!io->admit(io->context))return 0;
    ++s->reads;
    return io->read(io->context,pipe,POLARIS_STOP_MODEL_UPDATE,&value) &&
        !(value&~(POLARIS_GRPH_MODE_UPDATE_TAKEN_MASK|POLARIS_GRPH_SURFACE_UPDATE_TAKEN_MASK));
}
static int controls(const PolarisStopPlan *p,const PolarisStopModelIo *io,PolarisStopModelState *s,JcosU32 pipe,JcosU32 enable){
    return read_equal(io,s,pipe,0,p->expected[pipe][0]) && read_equal(io,s,pipe,3,enable) &&
        read_equal(io,s,pipe,17,p->expected[pipe][17]) && update_idle(io,s,pipe);
}
int polaris_stop_model_run(const PolarisStopPlan *input,PolarisStopModelState *s,const PolarisStopModelIo *input_io){
    if(!disjoint(input,sizeof(*input),s,sizeof(*s)) || !disjoint(input_io,sizeof(*input_io),s,sizeof(*s)))return 0;
    for(JcosU64 n=0;n<sizeof(*s);++n)if(((const unsigned char*)s)[n])return 0;
    /* Snapshot descriptors before invoking a callback. This is sequencing
     * policy, not a security boundary against an untrusted callback. */
    PolarisStopPlan p;PolarisStopModelIo io=*input_io;
    for(JcosU64 n=0;n<sizeof(p);++n)((unsigned char*)&p)[n]=((const unsigned char*)input)[n];
    s->self=s;s->started=1;
    if(!valid(&p) || !io.admit || !io.read || !io.write_zero)return 0;
    for(JcosU32 pipe=0;pipe<6;++pipe)for(JcosU32 f=0;f<POLARIS_STOP_FIELDS;++f)
        if(!read_equal(&io,s,pipe,f,p.expected[pipe][f]))return 0;
    for(JcosU32 pipe=0;pipe<6;++pipe)if((p.target_mask&(1U<<pipe)) && !update_idle(&io,s,pipe))return 0;
    for(JcosU32 pipe=0;pipe<6;++pipe){
        if(!(p.target_mask&(1U<<pipe)))continue;
        if(!controls(&p,&io,s,pipe,1) || !io.admit(io.context))return 0;
        s->attempted_mask|=1U<<pipe;
        if(!io.write_zero(io.context,pipe) || !controls(&p,&io,s,pipe,0))return 0;
        s->confirmed_mask|=1U<<pipe;
        for(JcosU32 f=0;f<POLARIS_STOP_FIELDS;++f)
            if(!read_equal(&io,s,p.active_pipe,f,p.expected[p.active_pipe][f]))return 0;
    }
    for(JcosU32 pipe=0;pipe<6;++pipe)for(JcosU32 f=0;f<POLARIS_STOP_FIELDS;++f){
        JcosU32 expected=((p.target_mask&(1U<<pipe)) && f==3)?0:p.expected[pipe][f];
        if(!read_equal(&io,s,pipe,f,expected))return 0;
    }
    if(!io.admit(io.context))return 0;s->complete=1;return 1;
}
