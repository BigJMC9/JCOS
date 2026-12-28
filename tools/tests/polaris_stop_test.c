#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "tests/polaris_stop_plan_test.h"
#include "../../user/drivers/amd_polaris_stop.h"
#include "../../user/drivers/amd_polaris_rom.h"
#define CHECK(x) do{if(!(x)){printf("FAIL line %u\n",__LINE__);return 1;}}while(0)
typedef struct {
    u32 regs[6][22],reads,admits,writes;
    u32 fail_read,fail_admit,fail_write,change_active,wrong_read,allones;
    bool store_before_fail,wrong_order,permuted;
} Model;
static PolarisStopPlan plan;
static Model model;
static int admit(void *p){Model *m=p;return m->admits++!=m->fail_admit;}
static int read_reg(void *p,u32 pipe,u32 field,u32 *out){
    Model *m=p;u32 n=m->reads++;
    if(pipe>=6 || field>=22){m->wrong_order=true;return 0;}
    if(n==m->fail_read)return 0;
    *out=n==m->allones?~0U:m->regs[pipe][field]^(n==m->wrong_read?1U:0U);return 1;
}
static int write_zero(void *p,u32 pipe){
    Model *m=p;u32 n=m->writes++;
    if(pipe!=(m->permuted?n:n+2) || n>=4){m->wrong_order=true;return 0;}
    if(n==m->fail_write && !m->store_before_fail)return 0;
    m->regs[pipe][3]=0;
    if(n==m->change_active)m->regs[0][6]^=256;
    return n!=m->fail_write;
}
static void fixture(void){
    memset(&model,0,sizeof(model));
    model.fail_read=model.fail_admit=model.fail_write=model.change_active=model.wrong_read=model.allones=~0U;
    for(u32 p=0;p<6;++p)memcpy(model.regs[p],plan.expected[p],21*sizeof(u32));
}
static int run(PolarisStopModelState *s){PolarisStopModelIo io={&model,admit,read_reg,write_zero};return polaris_stop_model_run(&plan,s,&io);}
static int model_tests(void){
    CHECK(polaris_stop_plan_test_fixture(&plan));fixture();PolarisStopModelState s={0};
    CHECK(run(&s) && s.complete && s.self==&s && s.attempted_mask==0x3C && s.confirmed_mask==0x3C);
    CHECK(s.reads==372 && model.reads==372 && model.admits==377 && model.writes==4 && !model.wrong_order);
    u32 calls=model.admits;CHECK(!run(&s) && model.admits==calls);PolarisStopModelState copy=s;CHECK(!run(&copy) && model.admits==calls);
    for(u32 n=0;n<372;++n){
        fixture();memset(&s,0,sizeof(s));model.fail_read=n;CHECK(!run(&s) && !s.complete && model.reads==n+1 && !model.wrong_order);
        u32 attempted=0,confirmed=0;
        for(u32 p=0;p<4;++p){if(n>=134+29*p)attempted|=4U<<p;if(n>=138+29*p)confirmed|=4U<<p;}
        CHECK(s.attempted_mask==attempted && s.confirmed_mask==confirmed);
        calls=model.admits;CHECK(!run(&s) && model.admits==calls);
        fixture();memset(&s,0,sizeof(s));model.allones=n;CHECK(!run(&s) && !s.complete && model.reads==n+1);
        fixture();memset(&s,0,sizeof(s));model.wrong_read=n;CHECK(!run(&s) && !s.complete && model.reads==n+1);
    }
    for(u32 n=0;n<377;++n){fixture();memset(&s,0,sizeof(s));model.fail_admit=n;CHECK(!run(&s) && !s.complete && model.admits==n+1);}
    for(u32 n=0;n<4;++n){
        for(u32 stored=0;stored<2;++stored){
            fixture();memset(&s,0,sizeof(s));model.fail_write=n;model.store_before_fail=stored;
            CHECK(!run(&s) && !s.complete && model.writes==n+1 && !model.wrong_order);
            CHECK(s.attempted_mask==((1U<<(n+3))-4) && s.confirmed_mask==((1U<<(n+2))-4));
            CHECK(model.regs[n+2][3]==(stored?0U:1U));
            calls=model.admits;CHECK(!run(&s) && model.admits==calls);
        }
        fixture();memset(&s,0,sizeof(s));model.change_active=n;CHECK(!run(&s) && !s.complete && model.writes==n+1);
        CHECK(s.attempted_mask==s.confirmed_mask);
        for(u32 bit=0;bit<32;++bit){
            fixture();memset(&s,0,sizeof(s));model.regs[n+2][21]=1U<<bit;
            if(bit==1 || bit==3)CHECK(run(&s));else CHECK(!run(&s) && !model.writes);
        }
    }
    for(u32 p=0;p<6;++p)for(u32 f=0;f<21;++f){
        fixture();memset(&s,0,sizeof(s));model.regs[p][f]^=1;CHECK(!run(&s) && !model.writes);
    }
    for(u32 n=0;n<8;++n){
        PolarisStopPlan saved=plan;((u32*)&plan)[n]^=n==7?~plan.memory_blockers:1U;
        /* CRC is diagnostic data, not authentication; model only uses schema. */
        fixture();memset(&s,0,sizeof(s));if(n!=5)CHECK(!run(&s) && !model.reads && !model.writes);
        plan=saved;
    }
    /* A CPU-only permutation uses descriptor state rather than embedded board
     * pipe/control constants. The physical kernel still admits one profile. */
    PolarisStopPlan saved=plan;
    for(u32 f=0;f<21;++f){u32 t=plan.expected[0][f];plan.expected[0][f]=plan.expected[5][f];plan.expected[5][f]=t;}
    plan.profile_id=2;plan.active_pipe=5;plan.target_mask=15;
    fixture();model.permuted=true;memset(&s,0,sizeof(s));CHECK(run(&s) && s.attempted_mask==15 && s.confirmed_mask==15 && !model.wrong_order && s.reads==372);
    plan=saved;
    fixture();memset(&s,0,sizeof(s));PolarisStopModelIo io={&model,admit,read_reg,write_zero};
    CHECK(!polaris_stop_model_run(0,&s,&io));CHECK(!polaris_stop_model_run(&plan,0,&io));
    CHECK(!polaris_stop_model_run(&plan,&s,0));CHECK(!polaris_stop_model_run(&plan,(PolarisStopModelState*)&plan,&io));
    CHECK(!polaris_stop_model_run(&plan,(PolarisStopModelState*)&io,&io));
    io.read=0;CHECK(!polaris_stop_model_run(&plan,&s,&io) && !model.reads && !model.writes);
    puts("POLARIS STOP MODEL: PASS;372 bounded reads;377 admission boundaries;4 zero stores;failure before/after every attempted store;no retries;active configuration preserved");return 0;
}
int main(int argc,char **argv){
    CHECK(polaris_stop_plan_test());CHECK(!model_tests());
    if(argc==3){
        FILE *f=fopen(argv[1],"rb");CHECK(f);u32 words[342];CHECK(fread(words,1,sizeof(words),f)==sizeof(words) && fgetc(f)==EOF && !ferror(f));CHECK(!fclose(f));
        static unsigned char rom[POLARIS_ROM_LIMIT];static PolarisRomInfo info;
        f=fopen(argv[2],"rb");CHECK(f);size_t size=fread(rom,1,sizeof(rom),f);CHECK(feof(f) && !ferror(f));CHECK(!fclose(f));
        polaris_rom_parse(rom,(u32)size,0x67DF1002,&info);CHECK(!info.status && info.crc32==0xE2CB542E);
        BootInfo boot={0};boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
        BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
        CHECK(polaris_stop_plan_build(polaris_profile_qualified(),&boot,&bar,words,info.memory,(u32)size,&plan));
        CHECK(plan.source_crc==0x3330481E && plan.target_mask==0x3C && plan.memory_blockers==63);
        fixture();PolarisStopModelState state={0};CHECK(run(&state));
        printf("STOP_REPLAY_JSON={\"source_crc\":%u,\"target_mask\":%u,\"requirements\":%u,\"memory_blockers\":%u,\"simulated_reads\":%u,\"simulated_stores\":%u,\"physical_stores\":0,\"physical_provider\":false,\"update_witnesses\":\"synthetic\"}\n",plan.source_crc,plan.target_mask,plan.requirements,plan.memory_blockers,state.reads,model.writes);
    }else CHECK(argc==1);
    puts("POLARIS STOP PROPOSAL: PASS;original profile only;complete joint decode;stable six pipes;all physical prerequisites outstanding");return 0;
}
