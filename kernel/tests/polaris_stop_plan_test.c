#include "polaris_stop_plan_test.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
static BootInfo boot;
static BootDisplayBar bar;
static u32 words[POLARIS_INVENTORY_LOADS];
static u64 rom[POLARIS_ROM_MEMORY_WORDS];
static void fixture(void){
    k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
    k_memset(&bar,0,sizeof(bar));bar.base=0x50000000;bar.size=0x10000000;bar.flags=15;
    k_memset(words,0,sizeof(words));k_memset(rom,0,sizeof(rom));
    for(u32 pipe=0;pipe<6;++pipe){
        u32 crtc=pipe?0x80400310U:0x80410311U;words[pipe]=words[336+pipe]=crtc;
        for(u32 sample=0;sample<2;++sample){
            u32 *v=words+6+sample*165+39+pipe*21;v[0]=crtc;v[3]=1;
            if(pipe<2){v[4]=0x0A10800A;v[7]=0xF4;v[8]=v[13]=1024;v[14]=768;}
        }
    }
    for(u32 sample=0;sample<2;++sample){
        u32 *s=words+6+sample*165;s[0]=0xF5FFF400;s[1]=0xF4000000;s[2]=8192;
        s[4]=0x0C0B8602;s[5]=s[6]=0x00FFFED8;
        const u32 engine[]={0,8,0x15000000,0x50000000,0,0,1,1};k_memcpy(s+29,engine,sizeof(engine));s[38]=0x04000300;
    }
    rom[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;rom[1]=32ULL<<48;rom[4]=32768;
}
static bool build(PolarisStopPlan *out){return polaris_stop_plan_build(polaris_profile_qualified(),&boot,&bar,words,rom,0x1D000,out);}
static bool zero(const void *p,usize bytes){for(usize n=0;n<bytes;++n)if(((const u8*)p)[n])return false;return true;}
bool polaris_stop_plan_test_fixture(PolarisStopPlan *out){fixture();return build(out);}
bool polaris_stop_plan_test(void){
    PolarisStopPlan plan;CHECK(polaris_stop_plan_test_fixture(&plan));
    CHECK(plan.version==1 && plan.profile_id==1 && plan.dce_version==112 && !plan.active_pipe && plan.target_mask==0x3C);
    CHECK(plan.requirements==31 && plan.memory_blockers==63 && plan.source_crc==polaris_inventory_crc(words));
    for(u32 p=0;p<6;++p)for(u32 f=0;f<21;++f)CHECK(plan.expected[p][f]==words[45+p*21+f]);
    for(u32 n=0;n<342;++n){fixture();words[n]=~0U;CHECK(!build(&plan) && zero(&plan,sizeof(plan)));}
    for(u32 p=0;p<6;++p)for(u32 f=0;f<21;++f){
        fixture();words[45+p*21+f]^=2;CHECK(!build(&plan) && zero(&plan,sizeof(plan)));
    }
    for(u32 p=0;p<6;++p){
        fixture();for(u32 s=0;s<2;++s)words[45+s*165+p*21+17]=1;CHECK(!build(&plan));
        fixture();for(u32 s=0;s<2;++s)words[45+s*165+p*21+3]=0;CHECK(!build(&plan));
        fixture();words[p]=words[336+p]=0x80410311;
        for(u32 s=0;s<2;++s)words[45+s*165+p*21]=0x80410311;
        CHECK(p==0?build(&plan):!build(&plan));
    }
    fixture();PolarisHardwareProfile copy;k_memcpy(&copy,polaris_profile_qualified(),sizeof(copy));
    CHECK(!polaris_stop_plan_build(&copy,&boot,&bar,words,rom,0x1D000,&plan) && zero(&plan,sizeof(plan)));
    CHECK(!polaris_stop_plan_build(0,&boot,&bar,words,rom,0x1D000,&plan));
    CHECK(!polaris_stop_plan_build(polaris_profile_qualified(),0,&bar,words,rom,0x1D000,&plan));
    CHECK(!polaris_stop_plan_build(polaris_profile_qualified(),&boot,0,words,rom,0x1D000,&plan));
    CHECK(!polaris_stop_plan_build(polaris_profile_qualified(),&boot,&bar,0,rom,0x1D000,&plan));
    CHECK(!polaris_stop_plan_build(polaris_profile_qualified(),&boot,&bar,words,0,0x1D000,&plan));
    fixture();boot.framebuffer_size+=4096;CHECK(!build(&plan));fixture();bar.size+=4096;CHECK(!build(&plan));
    fixture();u32 first=words[0];CHECK(!build((PolarisStopPlan*)words) && words[0]==first);
    CHECK(!build((PolarisStopPlan*)&boot) && boot.framebuffer_base==0x50000000);
    CHECK(!build((PolarisStopPlan*)rom) && rom[4]==32768);
    CHECK(!build(0));return true;
}
