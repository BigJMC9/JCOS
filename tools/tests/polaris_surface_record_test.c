#include <stdio.h>
#include "tests/polaris_surface_record_test.h"
#include "polaris_surface_record.h"
int main(void){
    if(!polaris_surface_record_test())return 1;
    PolarisSurfaceRecord record={0};u32 words[POLARIS_SURFACE_LOADS];
    for(u32 n=0;n<POLARIS_SURFACE_LOADS;++n)words[n]=0x10203040U+n;
    if(!polaris_surface_record_publish(&record,words,POLARIS_SURFACE_LOADS))return 1;
    PolarisSurfaceRecordChunk chunk;
    for(u32 n=0;n<POLARIS_SURFACE_RECORD_CHUNKS;++n){
        if(!polaris_surface_record_chunk(&record,n,&chunk))return 1;
        printf("%u %08X %08X\n",n,chunk.record_crc,chunk.crc);
    }
    return 0;
}
