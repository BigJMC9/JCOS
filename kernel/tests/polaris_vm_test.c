#include "polaris_vm_test.h"
#include "polaris_vm.h"
#include "lib.h"
#define CHECK(x) do {if(!(x))return false;} while(0)
bool polaris_vm_test(void){
 BootInfo boot;k_memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;boot.framebuffer_size=0x300000;
 BootDisplayBar bar={.base=0x50000000,.size=0x10000000,.flags=15};
 u32 v[POLARIS_VM_LOADS];k_memset(v,0,sizeof(v));PolarisVmObservation out;
 for(u32 i=0;i<6;++i)v[i]=v[64+i]=i?0x80400310U:0x80410311U;
 const u32 mem[4]={0xF5FFF400U,0xF4000000U,8192,0};
 for(u32 sample=0;sample<2;++sample){
  for(u32 f=0;f<4;++f)v[6+sample*29+f]=mem[f];
  for(u32 f=0;f<25;++f)v[10+sample*29+f]=f+1;
 }
 CHECK(polaris_vm_prefix(v) && polaris_vm_memory_prefix(&boot,&bar,v,false));
 CHECK(polaris_vm_decode(&boot,&bar,v,&out));
 CHECK(out.memory.installed_bytes==0x200000000ULL);
 for(u32 f=0;f<25;++f)CHECK(out.raw[f]==f+1);
 /* Unknown control/depth/address bits stay raw, never become a memory grant. */
 v[11]=v[40]=0xFFFFFFFE;CHECK(polaris_vm_decode(&boot,&bar,v,&out) && out.raw[1]==0xFFFFFFFE);
 v[11]=v[40]=2;
 for(u32 i=0;i<70;++i){u32 saved=v[i];v[i]=~0U;CHECK(!polaris_vm_decode(&boot,&bar,v,&out));CHECK(!out.memory.installed_bytes);v[i]=saved;}
 for(u32 f=0;f<29;++f){v[35+f]^=1;CHECK(!polaris_vm_decode(&boot,&bar,v,&out));v[35+f]^=1;}
 for(u32 i=0;i<6;++i){v[64+i]^=1;CHECK(!polaris_vm_decode(&boot,&bar,v,&out));v[64+i]^=1;}
 const u32 offsets[25]={0x1400,0x1410,0x1414,0x155C,0x157C,0x2034,0x2038,0x203C,0x1518,
  0x153C,0x1540,0x1544,0x1548,0x154C,0x1550,0x1554,0x1558,
  0x1438,0x143C,0x1440,0x1444,0x1448,0x144C,0x1450,0x1454};
 for(u32 f=0;f<25;++f){u32 o=~0U;CHECK(polaris_vm_offset(f,0x40000,&o) && o==offsets[f]);
  CHECK(!polaris_vm_offset(f,offsets[f]+3,&o) && !o);CHECK(polaris_vm_offset(f,offsets[f]+4,&o));}
 u32 o=~0U;CHECK(!polaris_vm_offset(25,~0ULL,&o) && !o);
 CHECK(!polaris_vm_offset(~0U,~0ULL,&o));CHECK(!polaris_vm_offset(0,~0ULL,0));
 CHECK(!polaris_vm_decode(0,&bar,v,&out));CHECK(!polaris_vm_decode(&boot,0,v,&out));
 CHECK(!polaris_vm_decode(&boot,&bar,0,&out));CHECK(!polaris_vm_decode(&boot,&bar,v,0));
 CHECK(!polaris_vm_prefix(0));CHECK(!polaris_vm_memory_prefix(&boot,&bar,0,false));
 return true;
}
