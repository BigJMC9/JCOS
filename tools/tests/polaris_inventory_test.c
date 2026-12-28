#include <stdio.h>
#include <string.h>
#include "tests/polaris_inventory_test.h"
#include "polaris_inventory.h"
#include "../../user/drivers/amd_polaris_rom.h"
static unsigned char rom_bytes[POLARIS_ROM_LIMIT];
static PolarisRomInfo info;
int main(int argc,char **argv){
 if(!polaris_inventory_test() || !polaris_inventory_record_test()){puts("POLARIS JOINT INVENTORY: FAILED");return 1;}
 if(argc==2){
  PolarisInventoryRecord record={0};u32 words[POLARIS_INVENTORY_LOADS];
  if(strcmp(argv[1],"--record"))return 1;
  for(u32 n=0;n<342;++n)words[n]=n;
  if(!polaris_inventory_record_publish(&record,words,342))return 1;
  PolarisInventoryRecordChunk chunk;
  for(u32 n=0;n<22;++n){
   if(!polaris_inventory_record_chunk(&record,n,&chunk))return 1;
   printf("%u %u %08X %08X\n",n,chunk.count,chunk.record_crc,chunk.crc);
  }
  return 0;
 }
 puts("POLARIS JOINT INVENTORY: PASS;342 ordered selectors;1027 read/all-ones/admission failures;shared decoder inputs;prefix refusal;no retries or ownership grant");
 if(argc!=1){
  u32 values[POLARIS_INVENTORY_LOADS];PolarisMemoryPlan plan;
  if(argc!=3)return 1;FILE *f=fopen(argv[1],"rb");if(!f)return 1;
  int good=fread(values,1,sizeof(values),f)==sizeof(values) && fgetc(f)==EOF && !ferror(f);
  if(fclose(f) || !good)return 1;
  f=fopen(argv[2],"rb");if(!f)return 1;
  size_t bytes=fread(rom_bytes,1,sizeof(rom_bytes),f);good=!ferror(f) && feof(f);if(fclose(f) || !good)return 1;
  polaris_rom_parse(rom_bytes,(JcosU32)bytes,0x67DF1002,&info);if(info.status || info.crc32!=0xE2CB542E)return 1;
  BootInfo boot={0};boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
  BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
  if(!polaris_inventory_decode(&boot,&bar,values,info.memory,(u32)bytes,&plan))return 1;
  printf("INVENTORY_REPLAY_JSON={\"blockers\":%u,\"unresolved_pipes\":%u,\"sources\":%u,\"exclusions\":%u,\"candidate_offset\":%llu,\"candidate_bytes\":%llu,\"engine_changed_mask\":%u,\"engine_flags\":[%u,%u],\"driver_offset\":%llu,\"driver_bytes\":%llu,\"ranges\":[",plan.blockers,plan.unresolved_pipes,plan.source_count,plan.exclusion_count,(unsigned long long)plan.candidate_offset,(unsigned long long)plan.candidate_bytes,plan.engine_changed_mask,plan.engine_flags[0],plan.engine_flags[1],(unsigned long long)plan.driver_offset,(unsigned long long)plan.driver_bytes);
  for(u32 i=0;i<plan.exclusion_count;++i)printf("%s{\"offset\":%llu,\"bytes\":%llu,\"sources\":%u}",i?",":"",(unsigned long long)plan.excluded[i].offset,(unsigned long long)plan.excluded[i].bytes,plan.excluded[i].sources);
  puts("]}");
 }
 return 0;
}
