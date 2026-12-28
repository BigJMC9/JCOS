#include "polaris_surface_record_test.h"
#include "polaris_surface_record.h"
#include "lib.h"
#define CHECK(x) do{if(!(x))return false;}while(0)
bool polaris_surface_record_test(void){
    PolarisSurfaceRecord record,copy;
    PolarisSurfaceRecordInfo info;
    PolarisSurfaceRecordChunk chunk;
    u32 words[POLARIS_SURFACE_LOADS];
    k_memset(&record,0,sizeof(record));
    for(u32 n=0;n<POLARIS_SURFACE_LOADS;++n)words[n]=0x10203040U+n;
    CHECK(!polaris_surface_record_info(&record,&info) && !info.words);
    CHECK(!polaris_surface_record_chunk(&record,0,&chunk) && !chunk.count);
    CHECK(!polaris_surface_record_publish(0,words,POLARIS_SURFACE_LOADS));
    CHECK(!polaris_surface_record_publish(&record,0,POLARIS_SURFACE_LOADS));
    CHECK(!polaris_surface_record_publish(&record,words,POLARIS_SURFACE_LOADS-1));
    CHECK(!polaris_surface_record_publish(&record,record.words,POLARIS_SURFACE_LOADS));
    CHECK(polaris_surface_record_publish(&record,words,POLARIS_SURFACE_LOADS));
    CHECK(polaris_surface_record_info(&record,&info) && info.words==272 && info.chunks==17);
    /* Independently generated with Python binascii.crc32(struct.pack('<272I', ...)). */
    CHECK(info.crc==0x365B8E1EU);
    CHECK(!polaris_surface_record_publish(&record,words,POLARIS_SURFACE_LOADS));
    k_memcpy(&copy,&record,sizeof(copy));
    CHECK(!polaris_surface_record_info(&copy,&info));
    CHECK(!polaris_surface_record_info(&record,(PolarisSurfaceRecordInfo*)record.words));
    CHECK(!polaris_surface_record_chunk(&record,0,(PolarisSurfaceRecordChunk*)record.words));
    for(u32 index=0;index<POLARIS_SURFACE_RECORD_CHUNKS;++index){
        CHECK(polaris_surface_record_chunk(&record,index,&chunk) && chunk.index==index && chunk.count==16);
        for(u32 n=0;n<chunk.count;++n)CHECK(chunk.words[n]==words[index*16+n]);
    }
    CHECK(!polaris_surface_record_chunk(&record,17,&chunk) && !chunk.count);
    CHECK(!polaris_surface_record_chunk(&record,~0U,&chunk));
    for(u32 n=0;n<POLARIS_SURFACE_LOADS;++n){
        record.words[n]^=1U;
        CHECK(!polaris_surface_record_info(&record,&info) && !info.words);
        CHECK(!polaris_surface_record_chunk(&record,n/16,&chunk) && !chunk.count);
        record.words[n]^=1U;
    }
    record.crc^=1U;CHECK(!polaris_surface_record_info(&record,&info));record.crc^=1U;
    CHECK(polaris_surface_record_info(&record,&info));
    u32 index;
    CHECK(polaris_surface_record_index("0",&index) && !index);
    CHECK(polaris_surface_record_index("16",&index) && index==16);
    const char *bad[]={0,"","00","01","17","-1","+1","1 "," 1","1x","4294967296","99999999999999999999999"};
    for(u32 n=0;n<sizeof(bad)/sizeof(*bad);++n)CHECK(!polaris_surface_record_index(bad[n],&index) && !index);
    CHECK(!polaris_surface_record_index("1",0));
    return true;
}
