#include "polaris_engine_test.h"
#include "polaris_engine.h"
#include "lib.h"
#define CHECK(x) do {if(!(x))return false;} while(0)
bool polaris_engine_test(void){
 BootInfo boot;k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
 BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
 u32 v[POLARIS_ENGINE_LOADS];k_memset(v,0,sizeof(v));PolarisEngineObservation out;
 for(u32 i=0;i<6;++i)v[i]=v[80+i]=i?0x80400310U:0x80410311U;
 const u32 mem[4]={0xF5FFF400U,0xF4000000U,8192,0};
 const u32 regs[8]={0,8,0x15000000,0x50000000,0,0,1,1};
 for(u32 n=0;n<2;++n){
  for(u32 f=0;f<4;++f)v[6+n*37+f]=mem[f];
  v[10+n*37]=0x0C0B8602;v[11+n*37]=v[12+n*37]=0x00FFFED8;
  for(u32 f=0;f<8;++f)v[35+n*37+f]=regs[f];
 }
 CHECK(polaris_engine_memory_prefix(&boot,&bar,v,false) && polaris_engine_vm_prefix(v,false));
 CHECK(polaris_engine_decode(&boot,&bar,v,&out) && out.flags[0]==127 && out.flags[1]==127 && !out.changed_mask);
 CHECK(out.vm.memory.installed_bytes==0x200000000ULL);
 for(u32 i=0;i<86;++i){u32 saved=v[i];v[i]=~0U;CHECK(!polaris_engine_decode(&boot,&bar,v,&out) && !out.vm.memory.installed_bytes);v[i]=saved;}
 for(u32 f=0;f<29;++f){v[43+f]^=1;CHECK(!polaris_engine_decode(&boot,&bar,v,&out));v[43+f]^=1;}
 for(u32 i=0;i<6;++i){v[80+i]^=1;CHECK(!polaris_engine_decode(&boot,&bar,v,&out));v[80+i]^=1;}
 for(u32 f=0;f<8;++f){v[72+f]^=1;CHECK(polaris_engine_decode(&boot,&bar,v,&out) && out.changed_mask==(1U<<f));CHECK(out.raw[1][f]==(regs[f]^1U));v[72+f]^=1;}
 const u32 field[9]={0,1,2,3,4,5,5,6,7};
 const u32 bit[9]={0x80000000,1,0x10000000,0x40000000,1,0x20,0x40,1,1};
 const u32 lost[9]={1,1,4,8,64,2,2,16,32};
 for(u32 i=0;i<9;++i){u32 f=field[i];v[35+f]^=bit[i];v[72+f]^=bit[i];
  CHECK(polaris_engine_decode(&boot,&bar,v,&out) && out.flags[0]==(127U&~lost[i]) && out.flags[1]==out.flags[0]);
  v[35+f]^=bit[i];v[72+f]^=bit[i];}
 for(u32 n=0;n<18;++n){u32 at=n<2?11+n:19+n-2;v[at]^=1;CHECK(!polaris_engine_vm_prefix(v,false) && !polaris_engine_decode(&boot,&bar,v,&out));v[at]^=1;}
 const u32 offsets[8]={0x8010,0x8008,0x86D8,0x8234,0x3B000,0xE4C,0xD048,0xD848};
 for(u32 f=0;f<8;++f){u32 o=~0U;CHECK(polaris_engine_offset(f,0x40000,&o) && o==offsets[f]);
  CHECK(!polaris_engine_offset(f,offsets[f]+3,&o) && !o);CHECK(polaris_engine_offset(f,offsets[f]+4,&o));}
 for(u32 i=0;i<4;++i){u32 page=~0U;const u32 pages[4]={0,0x8000,0xD000,0x3B000};CHECK(polaris_engine_page(i,&page) && page==pages[i]);}
 u32 o=~0U;CHECK(!polaris_engine_offset(8,~0ULL,&o) && !o);CHECK(!polaris_engine_offset(0,~0ULL,0));
 CHECK(!polaris_engine_page(4,&o) && !o);CHECK(!polaris_engine_page(0,0));
 CHECK(!polaris_engine_memory_prefix(&boot,&bar,0,false));CHECK(!polaris_engine_vm_prefix(0,false));
 CHECK(!polaris_engine_decode(0,&bar,v,&out));CHECK(!polaris_engine_decode(&boot,0,v,&out));
 CHECK(!polaris_engine_decode(&boot,&bar,0,&out));CHECK(!polaris_engine_decode(&boot,&bar,v,0));
 return true;
}
