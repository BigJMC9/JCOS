#include "polaris_surfaces.h"
#include "polaris_reservation.h"
#include "lib.h"

bool polaris_surfaces_offset(u32 pipe,u32 field,u64 bytes,u32 *out){
    if(!out)return false;*out=0;
    if(field<POLARIS_DISPLAY_REGISTER_COUNT)
        return jcos_polaris_register_offset(pipe,(PolarisDisplayRegister)field,bytes,out);
    if(pipe>=6 || field>=POLARIS_SURFACE_FIELDS)return false;
    u32 base;
    if(!jcos_polaris_register_offset(pipe,POLARIS_REG_GRPH_ENABLE,bytes,&base))return false;
    static const u32 delta[]={5,8,0x66,0x67,0x69,0x68};
    u32 offset=base+4U*delta[field-POLARIS_DISPLAY_REGISTER_COUNT];
    if(bytes<4 || offset>bytes-4)return false;
    *out=offset;return true;
}
static bool range(const PolarisMemoryMap *m,u32 low,u32 high,u64 bytes,PolarisSurfaceRange *r){
    u64 gpu=((u64)high<<32)|low;
    if((low&255U) || high>255 || !bytes || gpu<m->gpu_start || gpu>=m->gpu_end || bytes>m->gpu_end-gpu)return false;
    r->gpu=gpu;r->offset=gpu-m->gpu_start;r->bytes=bytes;r->present=true;
    r->in_aperture=r->offset<m->aperture_bytes && bytes<=m->aperture_bytes-r->offset;
    return true;
}
bool polaris_surfaces_decode(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,PolarisSurfacesObservation *out){
    if(!out)return false;k_memset(out,0,sizeof(*out));
    if(!v || !polaris_reservation_prefix_admitted(v))return false;
    for(u32 i=0;i<POLARIS_SURFACE_LOADS;++i)if(v[i]==~0U)return false;
    for(u32 i=0;i<6;++i)if(v[i]!=v[POLARIS_SURFACE_LOADS-6+i])return false;
    for(u32 i=0;i<POLARIS_SURFACE_SAMPLE;++i)if(v[6+i]!=v[6+POLARIS_SURFACE_SAMPLE+i])return false;
    u32 memory[8];
    for(u32 i=0;i<4;++i){memory[i]=v[6+i];memory[4+i]=v[6+POLARIS_SURFACE_SAMPLE+i];}
    PolarisSurfacesObservation result;k_memset(&result,0,sizeof(result));
    if(!polaris_memory_map_decode(boot,bar,memory,&result.memory))return false;
    for(u32 pipe=0;pipe<6;++pipe){
        PolarisSurfacePipe *p=&result.pipes[pipe];
        k_memcpy(p->raw,v+10+pipe*POLARIS_SURFACE_FIELDS,sizeof(p->raw));
        const u32 *s=p->raw;
        if(s[POLARIS_REG_CRTC_CONTROL]!=v[pipe])return false;
        if(s[POLARIS_REG_CRTC_CONTROL]&0x10001U)p->flags|=POLARIS_SURFACE_RUNNING;
        if(s[POLARIS_REG_GRPH_ENABLE]&1U)p->flags|=POLARIS_SURFACE_GRAPHICS;
        if(s[POLARIS_SURFACE_CURSOR_CONTROL]&1U)p->flags|=POLARIS_SURFACE_CURSOR;
        /* Deliberately narrow linear 32-bit geometry. Raw unsupported words
         * survive; they cannot accidentally produce a successful range. */
        if(p->flags&POLARIS_SURFACE_GRAPHICS){
            u32 control=s[POLARIS_REG_GRPH_CONTROL],pitch=s[POLARIS_REG_PITCH];
            u32 width=s[POLARIS_REG_X_END],height=s[POLARIS_REG_Y_END];
            u32 layout=control&(POLARIS_GRPH_DEPTH_MASK|POLARIS_GRPH_FORMAT_MASK|POLARIS_GRPH_ARRAY_MODE_MASK|
                POLARIS_GRPH_ADDRESS_TRANSLATION_ENABLE_MASK|POLARIS_GRPH_COLOR_EXPANSION_MODE_MASK);
            bool geometry=(layout==2U || layout==0x100002U) && pitch && pitch<=0x7FFFU &&
                width && width<=pitch && height && height<=0x7FFFU &&
                !s[POLARIS_REG_OFFSET_X] && !s[POLARIS_REG_OFFSET_Y] &&
                !s[POLARIS_REG_X_START] && !s[POLARIS_REG_Y_START];
            u64 bytes=(u64)pitch*height*4;
            if(!geometry || !range(&result.memory,s[POLARIS_REG_PRIMARY_LOW],s[POLARIS_REG_PRIMARY_HIGH],bytes,&p->primary))
                p->flags|=POLARIS_SURFACE_UNRESOLVED;
            if(s[POLARIS_SURFACE_SECONDARY_LOW] || s[POLARIS_SURFACE_SECONDARY_HIGH]){
                if(!geometry || !range(&result.memory,s[POLARIS_SURFACE_SECONDARY_LOW],s[POLARIS_SURFACE_SECONDARY_HIGH],bytes,&p->secondary))
                    p->flags|=POLARIS_SURFACE_UNRESOLVED;
            }
        }
        if(p->flags&POLARIS_SURFACE_CURSOR){
            if((s[POLARIS_SURFACE_CURSOR_SIZE]&~0x7F007FU) ||
                !range(&result.memory,s[POLARIS_SURFACE_CURSOR_LOW],s[POLARIS_SURFACE_CURSOR_HIGH],65536,&p->cursor))
                p->flags|=POLARIS_SURFACE_UNRESOLVED;
        }
        if(p->flags&POLARIS_SURFACE_UNRESOLVED)result.unresolved_mask|=1U<<pipe;
    }
    k_memcpy(out,&result,sizeof(result));return true;
}
