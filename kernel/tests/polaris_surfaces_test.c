#include "polaris_surfaces_test.h"
#include "polaris_surfaces.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
static u32 values[POLARIS_SURFACE_LOADS];
static PolarisSurfacesObservation observation;
bool polaris_surfaces_test(void){
    BootInfo boot;k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
    BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
    k_memset(values,0,sizeof(values));
    const u32 memory[]={0xF5FFF400,0xF4000000,8192,0};
    for(u32 pipe=0;pipe<6;++pipe)values[pipe]=values[POLARIS_SURFACE_LOADS-6+pipe]=pipe?0x80400310:0x80410311;
    for(u32 sample=0;sample<2;++sample){
        u32 *v=values+6+sample*POLARIS_SURFACE_SAMPLE;k_memcpy(v,memory,sizeof(memory));
        for(u32 pipe=0;pipe<6;++pipe){
            u32 *s=v+4+pipe*POLARIS_SURFACE_FIELDS;s[0]=values[pipe];
            if(pipe)continue;
            s[POLARIS_REG_GRPH_ENABLE]=1;s[POLARIS_REG_GRPH_CONTROL]=0x0A10800A;
            s[POLARIS_REG_PRIMARY_HIGH]=0xF4;s[POLARIS_REG_PITCH]=1024;
            s[POLARIS_REG_X_END]=1024;s[POLARIS_REG_Y_END]=768;
            s[POLARIS_SURFACE_SECONDARY_HIGH]=0xF4;s[POLARIS_SURFACE_SECONDARY_LOW]=0x01000000;
            s[POLARIS_SURFACE_CURSOR_CONTROL]=0x201;s[POLARIS_SURFACE_CURSOR_HIGH]=0xF4;
            s[POLARIS_SURFACE_CURSOR_LOW]=0x02000000;s[POLARIS_SURFACE_CURSOR_SIZE]=0x7F007F;
        }
    }
    CHECK(polaris_surfaces_decode(&boot,&bar,values,&observation) && !observation.unresolved_mask);
    CHECK(observation.pipes[0].flags==7 && observation.pipes[0].primary.bytes==0x300000);
    CHECK(observation.pipes[0].secondary.offset==0x1000000 && observation.pipes[0].cursor.bytes==65536);
    CHECK(observation.pipes[0].cursor.in_aperture && !observation.pipes[1].flags);
    for(u32 i=0;i<POLARIS_SURFACE_LOADS;++i){u32 saved=values[i];values[i]=~0U;
        CHECK(!polaris_surfaces_decode(&boot,&bar,values,&observation) && !observation.memory.installed_bytes);values[i]=saved;}
    for(u32 i=0;i<POLARIS_SURFACE_SAMPLE;++i){values[6+POLARIS_SURFACE_SAMPLE+i]^=1;
        CHECK(!polaris_surfaces_decode(&boot,&bar,values,&observation));values[6+POLARIS_SURFACE_SAMPLE+i]^=1;}
    /* Stable unsupported active geometry cannot masquerade as a complete map. */
    const u32 fields[]={POLARIS_REG_GRPH_CONTROL,POLARIS_REG_PITCH,POLARIS_REG_OFFSET_X,POLARIS_REG_Y_START,
        POLARIS_REG_PRIMARY_LOW,POLARIS_REG_PRIMARY_HIGH,POLARIS_SURFACE_SECONDARY_HIGH,POLARIS_SURFACE_CURSOR_HIGH,POLARIS_SURFACE_CURSOR_SIZE};
    const u32 bad[]={0x200002,0,1,1,1,0x100,0xF6,0xF6,0x80000000};
    for(u32 i=0;i<ARRAY_COUNT(fields);++i){
        u32 at=10+fields[i],saved=values[at];values[at]=values[at+POLARIS_SURFACE_SAMPLE]=bad[i];
        CHECK(polaris_surfaces_decode(&boot,&bar,values,&observation) && observation.unresolved_mask==1 &&
            (observation.pipes[0].flags&POLARIS_SURFACE_UNRESOLVED));
        values[at]=values[at+POLARIS_SURFACE_SAMPLE]=saved;
    }
    /* GPU ranges beyond the visible aperture remain valid diagnostic ranges. */
    u32 at=10+POLARIS_SURFACE_CURSOR_LOW;values[at]=values[at+POLARIS_SURFACE_SAMPLE]=0x18000000;
    CHECK(polaris_surfaces_decode(&boot,&bar,values,&observation) && !observation.unresolved_mask && !observation.pipes[0].cursor.in_aperture);
    values[at]=values[at+POLARIS_SURFACE_SAMPLE]=0x02000000;
    for(u32 pipe=0;pipe<6;++pipe)for(u32 f=0;f<POLARIS_SURFACE_FIELDS;++f){
        u32 offset;CHECK(polaris_surfaces_offset(pipe,f,0x40000,&offset));
        u32 expected=offset;CHECK(!polaris_surfaces_offset(pipe,f,expected+3,&offset) && !offset);
        CHECK(polaris_surfaces_offset(pipe,f,expected+4,&offset) && offset==expected);
    }
    u32 offset=1;CHECK(!polaris_surfaces_offset(6,0,~0ULL,&offset) && !offset);
    CHECK(!polaris_surfaces_offset(0,POLARIS_SURFACE_FIELDS,~0ULL,&offset));
    CHECK(!polaris_surfaces_offset(0,0,~0ULL,0));
    CHECK(!polaris_surfaces_decode(0,&bar,values,&observation));CHECK(!polaris_surfaces_decode(&boot,0,values,&observation));
    CHECK(!polaris_surfaces_decode(&boot,&bar,0,&observation));CHECK(!polaris_surfaces_decode(&boot,&bar,values,0));
    return true;
}
