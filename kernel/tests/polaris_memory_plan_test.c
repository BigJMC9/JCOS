#include "polaris_memory_plan_test.h"
#include "polaris_memory_plan.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
static BootInfo boot;
static BootDisplayBar bar;
static u32 reservation[POLARIS_RESERVATION_LOADS],surfaces[POLARIS_SURFACE_LOADS],engines[POLARIS_ENGINE_LOADS];
static u64 rom[POLARIS_ROM_MEMORY_WORDS];
static PolarisMemoryPlan plan;
static void fixture(void){
    k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
    k_memset(&bar,0,sizeof(bar));bar.base=0x50000000;bar.size=0x10000000;bar.flags=15;
    k_memset(reservation,0,sizeof(reservation));k_memset(surfaces,0,sizeof(surfaces));k_memset(engines,0,sizeof(engines));
    const u32 memory[]={0xF5FFF400,0xF4000000,8192,0},engine[]={0,8,0x15000000,0x50000000,0,0,1,1};
    for(u32 pipe=0;pipe<6;++pipe){
        u32 crtc=pipe?0x80400310:0x80410311;
        reservation[pipe]=reservation[18+pipe]=crtc;
        surfaces[pipe]=surfaces[266+pipe]=crtc;engines[pipe]=engines[80+pipe]=crtc;
        for(u32 sample=0;sample<2;++sample)surfaces[10+sample*130+pipe*21]=crtc;
    }
    for(u32 sample=0;sample<2;++sample){
        k_memcpy(reservation+6+sample*6,memory,sizeof(memory));reservation[11+sample*6]=0x04000300;
        k_memcpy(surfaces+6+sample*130,memory,sizeof(memory));k_memcpy(engines+6+sample*37,memory,sizeof(memory));
        engines[10+sample*37]=0x0C0B8602;engines[11+sample*37]=engines[12+sample*37]=0x00FFFED8;
        k_memcpy(engines+35+sample*37,engine,sizeof(engine));
        u32 *p=surfaces+10+sample*130;p[POLARIS_REG_GRPH_ENABLE]=1;p[POLARIS_REG_GRPH_CONTROL]=2;
        p[POLARIS_REG_PRIMARY_HIGH]=0xF4;p[POLARIS_REG_PITCH]=p[POLARIS_REG_X_END]=1024;p[POLARIS_REG_Y_END]=768;
    }
    rom[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;rom[1]=32ULL<<48;rom[2]=rom[3]=0;rom[4]=32768;
}
static void field(u32 pipe,u32 index,u32 value){
    for(u32 sample=0;sample<2;++sample)surfaces[10+sample*130+pipe*21+index]=value;
}
static bool build(void){return polaris_memory_plan_build(&boot,&bar,reservation,surfaces,engines,rom,0x1D000,&plan);}
static bool cleared(void){for(usize n=0;n<sizeof(plan);++n)if(((u8*)&plan)[n])return false;return true;}
static bool rejected(void){k_memset(&plan,0xA5,sizeof(plan));return !build() && cleared();}
static void address(u32 pipe,u32 kind,u64 offset){
    u64 gpu=0xF400000000ULL+offset;
    const u32 low[]={POLARIS_REG_PRIMARY_LOW,POLARIS_SURFACE_SECONDARY_LOW,POLARIS_SURFACE_CURSOR_LOW};
    const u32 high[]={POLARIS_REG_PRIMARY_HIGH,POLARIS_SURFACE_SECONDARY_HIGH,POLARIS_SURFACE_CURSOR_HIGH};
    field(pipe,low[kind],(u32)gpu);field(pipe,high[kind],(u32)(gpu>>32));
}
static void firmware(u32 offset,u32 bytes){
    rom[1]=(32ULL<<48)|((u64)(bytes/1024)<<32)|(offset/1024);rom[2]=offset;rom[3]=bytes;
}
static bool oracle(void){
    u32 seed=0x5702310;
    for(u32 run=0;run<32;++run){
        fixture();bar.size=0x4000000;seed=seed*1664525U+1013904223U;
        u64 secondary=0x1000000ULL+((seed>>4)&0x1FFFU)*256;
        u64 cursor=0x2000000ULL+((seed>>17)&0x1FFFU)*256;
        u64 fw=run%2?0x3000000:0,fw_bytes=run%2?0x100000:0,driver=fw?fw-32768:bar.size-32768;
        address(0,1,secondary);address(0,2,cursor);field(0,POLARIS_SURFACE_CURSOR_CONTROL,1);
        firmware((u32)fw,(u32)fw_bytes);CHECK(build() && plan.blockers==31);
        const u64 start[]={0,fw,driver,secondary,cursor};
        const u64 bytes[]={0x900000,fw_bytes,32768,0x300000,65536};
        u64 first=~0ULL,best=0,best_start=0;
        for(u32 page=0;page<=16384;++page){
            u64 x=(u64)page*4096;bool occupied=page==16384;
            for(u32 i=0;i<5;++i)if(bytes[i] && x<start[i]+bytes[i] && start[i]<x+4096)occupied=true;
            if(page<16384){
                bool covered=false;
                for(u32 i=0;i<plan.exclusion_count;++i)
                    if(x>=plan.excluded[i].offset && x<plan.excluded[i].offset+plan.excluded[i].bytes)covered=true;
                CHECK(occupied==covered);
            }
            if(occupied){if(first!=~0ULL && x-first>best){best=x-first;best_start=first;}first=~0ULL;}
            else if(first==~0ULL && page%4096==0)first=x;
        }
        CHECK(plan.candidate_offset==best_start && plan.candidate_bytes==best);
    }
    return true;
}
bool polaris_memory_plan_test(void){
    fixture();CHECK(build() && plan.blockers==31 && plan.exclusion_count==2 && plan.source_count==3);
    CHECK(plan.excluded[0].offset==0 && plan.excluded[0].bytes==0x900000 &&
        plan.excluded[0].sources==(POLARIS_PLAN_LOW_SOURCE|POLARIS_PLAN_SURFACE_SOURCE(0,0)));
    CHECK(plan.candidate_offset==0x1000000 && plan.candidate_bytes==0xEFF8000);
    rom[1]=rom[4]=0;
    CHECK(build() && plan.blockers==27 && plan.exclusion_count==1 && !plan.driver_bytes && plan.candidate_bytes==0xF000000);
    fixture();bar.size=0x1000000;CHECK(build() && !plan.candidate_bytes && plan.blockers==31);
    fixture();
    address(0,1,0x2000000);address(0,2,0x3000000);field(0,POLARIS_SURFACE_CURSOR_CONTROL,1);
    CHECK(build() && plan.exclusion_count==4 && plan.source_count==5 && plan.blockers==31);
    CHECK(plan.candidate_offset==0x4000000 && plan.candidate_bytes==0xBFF8000);
    address(0,1,0x900000);firmware(0xC00000,0x100000);
    CHECK(build() && plan.excluded[0].bytes==0xD00000 && plan.excluded[0].sources==31);
    fixture();address(0,1,0x20000000);
    CHECK(build() && plan.exclusion_count==3 && plan.excluded[2].offset==0x20000000 && plan.excluded[2].bytes==0x300000);
    CHECK(plan.candidate_offset==0x1000000 && plan.candidate_bytes==0xEFF8000);
    fixture();field(2,POLARIS_REG_GRPH_ENABLE,1);
    CHECK(build() && plan.unresolved_pipes==4 && plan.blockers==63 && !plan.candidate_bytes && !plan.candidate_offset);
    fixture();engines[35]^=2;engines[72]^=2;
    CHECK(build() && plan.engine_changed_mask==0 && plan.engine_flags[0]==127 && plan.blockers==31);
    engines[72]^=2;CHECK(build() && plan.engine_changed_mask==1 && plan.blockers==95 && !plan.candidate_bytes);
    fixture();engines[37]=engines[74]=0;
    CHECK(build() && plan.blockers==95 && !plan.candidate_bytes);
    fixture();surfaces[9]=surfaces[139]=1;CHECK(rejected());
    fixture();surfaces[1]=surfaces[267]=surfaces[31]=surfaces[161]=0;CHECK(rejected());
    fixture();engines[11]|=1;engines[48]|=1;CHECK(rejected());
    fixture();for(u32 n=0;n<POLARIS_SURFACE_LOADS;++n){u32 saved=surfaces[n];surfaces[n]=~0U;CHECK(rejected());surfaces[n]=saved;}
    CHECK(!polaris_memory_plan_build(&boot,&bar,reservation,surfaces,engines,rom,0x1D000,(PolarisMemoryPlan*)surfaces));
    CHECK(build());
    fixture();firmware(0xC000000,0x100000);
    for(u32 pipe=0;pipe<6;++pipe){
        field(pipe,POLARIS_REG_GRPH_ENABLE,1);field(pipe,POLARIS_REG_GRPH_CONTROL,2);
        field(pipe,POLARIS_REG_PITCH,1024);field(pipe,POLARIS_REG_X_END,1024);field(pipe,POLARIS_REG_Y_END,768);
        field(pipe,POLARIS_SURFACE_CURSOR_CONTROL,1);
        for(u32 kind=0;kind<3;++kind)address(pipe,kind,(u64)(pipe*3+kind+1)*0x800000);
    }
    CHECK(build() && plan.source_count==21 && plan.exclusion_count<=21 && plan.blockers==31);
    CHECK(!polaris_memory_plan_build(0,&bar,reservation,surfaces,engines,rom,0x1D000,&plan) && cleared());
    CHECK(!polaris_memory_plan_build(&boot,&bar,0,surfaces,engines,rom,0x1D000,&plan) && cleared());
    CHECK(!polaris_memory_plan_build(&boot,&bar,reservation,0,engines,rom,0x1D000,&plan) && cleared());
    CHECK(!polaris_memory_plan_build(&boot,&bar,reservation,surfaces,0,rom,0x1D000,&plan) && cleared());
    CHECK(!polaris_memory_plan_build(&boot,&bar,reservation,surfaces,engines,0,0x1D000,&plan) && cleared());
    CHECK(!polaris_memory_plan_build(&boot,&bar,reservation,surfaces,engines,rom,0x1D000,0));
    return oracle();
}
