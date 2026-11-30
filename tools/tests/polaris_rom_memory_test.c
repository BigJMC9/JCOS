#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "../../user/drivers/amd_polaris_rom.h"
#include "../../kernel/tests/polaris_rom_fixture.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"ROM memory test line%d:%s\n",__LINE__,#x);return 1;}}while(0)
static unsigned char b[POLARIS_ROM_LIMIT];
static PolarisRomInfo info;
static int failure(unsigned status){
 CHECK(!info.status && info.count==2 && info.connectors[0] && info.memory[0]==status);
 for(unsigned n=1;n<5;++n)CHECK(!info.memory[n]);
 CHECK(polaris_rom_memory_report_valid(info.memory,512));return 0;
}
int main(int argc,char **argv){
 const JcosU64 expected[5]={0x000C01D005010000ULL,0x0020004000400000ULL,0x100000000ULL,0x10000,0x8000};
 rom_memory_fixture(b);polaris_rom_parse(b,512,0x67DF1002,&info);CHECK(!info.status);
 for(unsigned n=0;n<5;++n)CHECK(info.memory[n]==expected[n] && polaris_rom_query(&info,POLARIS_ROM_MEMORY_BASE+n)==expected[n]);
 CHECK(polaris_rom_memory_report_valid(info.memory,512));
 const unsigned bad[][3]={{0xCA,0,1},{0xCA,0x48,2},{0xCA,0xFE,2},{0x1D0,11,2},{0x1D0,13,2},
  {0x1D2,2,3},{0x1D3,1,3},{0x1D3,4,3},{0x1D3,6,3},{0x1D7,0xC0,4}};
 for(unsigned n=0;n<sizeof(bad)/sizeof(bad[0]);++n){
  rom_memory_fixture(b);
  if(bad[n][0]==0xCA)rom_put16(b,0xCA,n==2?510:bad[n][1]);else b[bad[n][0]]=(unsigned char)bad[n][1];
  rom_checksum(b);memset(&info,0xA5,sizeof(info));polaris_rom_parse(b,512,0x67DF1002,&info);CHECK(!failure(bad[n][2]));
 }
 /* Mask flags before widening;all defined flags remain declarations only. */
 for(unsigned flag=0;flag<3;++flag){
  rom_memory_fixture(b);b[0x1D7]=(unsigned char)(flag<<6);rom_checksum(b);polaris_rom_parse(b,512,0x67DF1002,&info);
  CHECK(!(info.memory[0]&65535U) && info.memory[2]==0x100000000ULL && polaris_rom_memory_report_valid(info.memory,512));
 }
 rom_memory_fixture(b);b[0x1D4]=b[0x1D5]=b[0x1D6]=255;b[0x1D7]=0x3F;rom_put16(b,0x1D8,1);rom_put16(b,0x1DA,65535);rom_checksum(b);
 polaris_rom_parse(b,512,0x67DF1002,&info);CHECK(!(info.memory[0]&65535) && info.memory[2]==(1ULL<<40)-1024 && info.memory[3]==1024 && info.memory[4]==67107840);
 rom_put16(b,0x1D8,2);rom_checksum(b);polaris_rom_parse(b,512,0x67DF1002,&info);CHECK(!failure(POLARIS_ROM_MEMORY_EXTENT));
 /* Kernel-side envelope/derived-extent validation:never trust a peer's bytes. */
 unsigned rejected=0,admitted=0;
 for(unsigned word=0;word<5;++word)for(unsigned bit=0;bit<64;++bit){
  JcosU64 forged[5];memcpy(forged,expected,sizeof(forged));forged[word]^=1ULL<<bit;
  unsigned at=(unsigned)((forged[0]>>32)&65535U);
  int permitted=(word==0 && bit>=32 && bit<48 && at>=0x4A && at<=500) ||
   (word==1 && (bit==30 || bit==31));
  CHECK(polaris_rom_memory_report_valid(forged,512)==permitted);
  if(permitted)++admitted;else ++rejected;
 }
 CHECK(!polaris_rom_memory_report_valid(0,512) && !polaris_rom_memory_report_valid(expected,475));
 /* Direct decoder boundaries end against an inaccessible page. */
 unsigned char *guard;
#ifdef _WIN32
 guard=VirtualAlloc(0,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);CHECK(guard);DWORD previous;CHECK(VirtualProtect(guard+4096,4096,PAGE_NOACCESS,&previous));
#else
 guard=mmap(0,8192,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);CHECK(guard!=MAP_FAILED);CHECK(!mprotect(guard+4096,4096,PROT_NONE));
#endif
 rom_memory_fixture(b);polaris_rom_parse(b,512,0x67DF1002,&info);PolarisRomInfo directory=info;
 for(unsigned n=0;n<=512;++n){
  unsigned char *p=guard+4096-n;memcpy(p,b,n);info=directory;polaris_rom_memory_parse(p,n,&info);
  if(n>=476)CHECK(!memcmp(info.memory,expected,sizeof(expected)));
  else {CHECK(info.memory[0]==POLARIS_ROM_MEMORY_BOUNDS);for(unsigned f=1;f<5;++f)CHECK(!info.memory[f]);}
 }
#ifdef _WIN32
 CHECK(VirtualFree(guard,0,MEM_RELEASE));
#else
 CHECK(!munmap(guard,8192));
#endif
 printf("ROM MEMORY1.5: PASS;64-bit offsets,defined flags,10malformed cases,40-bit boundary,320receiver mutations(%urefused/%uvalid declarations),513protected prefixes;no allocation authority\n",rejected,admitted);
 if(argc==2){
  FILE *f=fopen(argv[1],"rb");CHECK(f);size_t size=fread(b,1,sizeof(b),f);CHECK(!ferror(f) && feof(f));CHECK(!fclose(f));
  polaris_rom_parse(b,(JcosU32)size,0x67DF1002,&info);
  const JcosU64 actual[5]={0x000C9AF805010000ULL,0x0020000000000000ULL,0,0,32768};
  CHECK(size==118784 && !info.status && info.crc32==0xE2CB542EU && !memcmp(info.memory,actual,sizeof(actual)));
  CHECK(polaris_rom_memory_report_valid(info.memory,info.image_bytes));
  puts("ACTUAL RX570 ROM REPLAY: PASS;table0x9AF8/revision1.5;zero firmware block;32KiB driver scratch request;placement unresolved");
 }
 return 0;
}
