#include <stdio.h>
#include "tests/polaris_memory_plan_test.h"
#include "polaris_memory_plan.h"
#include "../../user/drivers/amd_polaris_rom.h"
static unsigned char rom_bytes[POLARIS_ROM_LIMIT];
static PolarisRomInfo info;
static int exact(const char *path,void *out,size_t bytes){
    FILE *f=fopen(path,"rb");if(!f)return 0;
    int ok=fread(out,1,bytes,f)==bytes && fgetc(f)==EOF && !ferror(f);
    return fclose(f)==0 && ok;
}
int main(int argc,char **argv){
    if(!polaris_memory_plan_test()){puts("POLARIS MEMORY PLAN: FAILED");return 1;}
    puts("POLARIS MEMORY PLAN: PASS;21 source ranges;provenance/rounding/outside-aperture;unknown surfaces/engine suppress gap;32 independent page oracles;permanent ownership/completion/coherence blockers;no GPU IO");
    if(argc!=1){
        u32 surfaces[272],reservation[24],engine[86];PolarisMemoryPlan plan;
        if(argc!=5 || !exact(argv[1],surfaces,sizeof(surfaces)) || !exact(argv[2],reservation,sizeof(reservation)) || !exact(argv[3],engine,sizeof(engine)))return 1;
        FILE *f=fopen(argv[4],"rb");if(!f)return 1;
        size_t bytes=fread(rom_bytes,1,sizeof(rom_bytes),f);int good=!ferror(f) && feof(f);if(fclose(f) || !good)return 1;
        polaris_rom_parse(rom_bytes,(JcosU32)bytes,0x67DF1002,&info);
        if(info.status || info.crc32!=0xE2CB542E)return 1;
        BootInfo boot={0};boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
        BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
        if(!polaris_memory_plan_build(&boot,&bar,reservation,surfaces,engine,info.memory,(u32)bytes,&plan) ||
           plan.blockers!=63 || plan.unresolved_pipes!=60 || plan.candidate_bytes || plan.candidate_offset ||
           plan.driver_offset!=0xFFF8000 || plan.driver_bytes!=32768 || plan.exclusion_count!=2)return 1;
        printf("ARCHIVAL RX570 REPLAY: PASS;blockers=0x%X;unresolved=0x%X;sources=%u;exclusions=%u;candidate=0;scratch=0x%llX+%llu;SEPARATE BOOTS,NOT LIVE OWNERSHIP\n",plan.blockers,plan.unresolved_pipes,plan.source_count,plan.exclusion_count,(unsigned long long)plan.driver_offset,(unsigned long long)plan.driver_bytes);
    }
    return 0;
}
