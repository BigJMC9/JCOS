#include <stdio.h>
#include <string.h>
#include "tests/polaris_pipe_state_test.h"
#include "polaris_pipe_state.h"
int main(int argc,char **argv){
 if(!polaris_pipe_state_test())return 1;
 if(argc==2 && !strcmp(argv[1],"--record")){
  PolarisPipeStateRecord r={0};u32 words[84],copy[84],crc;
  for(u32 n=0;n<84;++n)words[n]=n;
  if(!polaris_pipe_state_record_publish(&r,words) || !polaris_pipe_state_record_copy(&r,copy,&crc))return 1;
  printf("%08X\n",crc);for(u32 n=0;n<84;++n)printf("%08X",copy[n]);puts("");return 0;
 }
 if(argc==3 && !strcmp(argv[1],"--snapshot")){
  FILE *f=fopen(argv[2],"rb");u32 words[84];PolarisPipeStateObservation o;
  if(!f)return 1;
  for(u32 n=0;n<84;++n){words[n]=0;for(u32 byte=0;byte<4;++byte){int v=fgetc(f);if(v==EOF){fclose(f);return 1;}words[n]|=(u32)v<<(8*byte);}}
  int tail=fgetc(f);fclose(f);if(tail!=EOF || !polaris_pipe_state_decode(words,&o))return 1;
  printf("{\"crc32\":%u,\"changed_power\":%u,\"changed_display\":%u,\"samples\":[",polaris_pipe_state_crc(words),o.changed_power_mask,o.changed_display_mask);
  for(u32 sample=0;sample<2;++sample){
   if(sample)putchar(',');printf("{\"update_busy\":%u,\"update_outside_subset\":%u,\"stopped_enabled\":%u,\"reserved_power\":%u,\"pipes\":[",o.update_busy_mask[sample],o.update_unknown_mask[sample],o.stopped_enabled_mask[sample],o.reserved_power_mask[sample]);
   for(u32 pipe=0;pipe<6;++pipe){if(pipe)putchar(',');putchar('[');for(u32 field=0;field<7;++field){if(field)putchar(',');printf("%u",o.raw[sample][pipe][field]);}putchar(']');}printf("]}");
  }puts("]}");return 0;
 }
 if(argc!=1)return 1;
 puts("POLARIS PIPE STATE: PASS;84 selectors;253 read/all-ones/admission failures;power/update changes retained;record corruption and aliases;no write or power-state authority");return 0;
}
