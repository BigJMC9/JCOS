#include "amd_polaris_rom.h"
static JcosU32 u16(const unsigned char *b){return (JcosU32)b[0]|((JcosU32)b[1]<<8);}
static int range(JcosU32 bytes,JcosU32 at,JcosU32 count){return at<=bytes && count<=bytes-at;}
void polaris_rom_memory_parse(const unsigned char *b,JcosU32 bytes,PolarisRomInfo *o){
 if(!o)return;
 for(JcosU32 n=0;n<POLARIS_ROM_MEMORY_WORDS;++n)o->memory[n]=0;
 if(o->status)return;
 o->memory[0]=POLARIS_ROM_MEMORY_BOUNDS;
 if(!b || bytes>POLARIS_ROM_LIMIT || o->master_data<0x4AU ||
    !range(bytes,o->master_data,28))return;
 const unsigned char *master=b+o->master_data;
 if(u16(master)<28 || !range(bytes,o->master_data,u16(master)) || master[2]!=1 || master[3]!=1)return;
 /* ATOM_MASTER_LIST_OF_DATA_TABLES entry11,one record in table1.5. */
 JcosU32 at=u16(master+4+11*2);
 if(!at){o->memory[0]=POLARIS_ROM_MEMORY_ABSENT;return;}
 if(at<0x4AU || !range(bytes,at,4))return;
 const unsigned char *p=b+at;
 if(u16(p)!=12 || !range(bytes,at,12))return;
 if(p[2]!=1 || p[3]!=5){o->memory[0]=POLARIS_ROM_MEMORY_REVISION;return;}
 JcosU32 start=u16(p+4)|(u16(p+6)<<16),firmware=u16(p+8),driver=u16(p+10);
 if((start>>30)>2U){o->memory[0]=POLARIS_ROM_MEMORY_FLAGS;return;}
 /* Version1.4 changed the start-offset unit to KB;1.5 retains it and
  * names the last word driver scratch KB. Flags are not address bits. */
 JcosU64 offset=(JcosU64)(start&0x3FFFFFFFU)*1024ULL,used=(JcosU64)firmware*1024ULL;
 if(used>(1ULL<<40)-offset){o->memory[0]=POLARIS_ROM_MEMORY_EXTENT;return;}
 o->memory[0]=((JcosU64)at<<32)|(12ULL<<48)|(5ULL<<24)|(1ULL<<16);
 o->memory[1]=(JcosU64)start|((JcosU64)firmware<<32)|((JcosU64)driver<<48);
 o->memory[2]=offset;o->memory[3]=used;o->memory[4]=(JcosU64)driver*1024ULL;
}
