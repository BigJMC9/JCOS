#include "polaris_surface_record.h"
#include "lib.h"

/* IEEE CRC32 over explicit little-endian words. This detects transfer damage;
 * it is not authentication or a proof of hardware provenance/ownership. */
static u32 fold(u32 crc,u32 word){
    for(u32 byte=0;byte<4;++byte){
        crc^=(word>>(byte*8U))&255U;
        for(u32 bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1U)?0xEDB88320U:0U);
    }
    return crc;
}
static u32 words_crc(const u32 *words,u32 count){
    u32 crc=~0U;
    for(u32 n=0;n<count;++n)crc=fold(crc,words[n]);
    return ~crc;
}
static bool disjoint(const void *a,usize an,const void *b,usize bn){
    usize x=(usize)a,y=(usize)b;
    return a && b && x<=~(usize)0-an && y<=~(usize)0-bn && (x+an<=y || y+bn<=x);
}
static bool valid(const PolarisSurfaceRecord *record){
    return record && record->self==record && record->published &&
        record->crc==words_crc(record->words,POLARIS_SURFACE_LOADS);
}
bool polaris_surface_record_publish(PolarisSurfaceRecord *record,const u32 *words,u32 count){
    if(count!=POLARIS_SURFACE_LOADS || !disjoint(record,sizeof(*record),words,sizeof(record->words)))return false;
    for(usize n=0;n<sizeof(*record);++n)if(((const u8*)record)[n])return false;
    k_memcpy(record->words,words,sizeof(record->words));
    record->crc=words_crc(record->words,count);record->self=record;record->published=true;
    return true;
}
bool polaris_surface_record_info(const PolarisSurfaceRecord *record,PolarisSurfaceRecordInfo *out){
    if(!disjoint(record,sizeof(*record),out,sizeof(*out)))return false;
    k_memset(out,0,sizeof(*out));
    if(!valid(record))return false;
    out->words=POLARIS_SURFACE_LOADS;out->chunks=POLARIS_SURFACE_RECORD_CHUNKS;out->crc=record->crc;
    return true;
}
bool polaris_surface_record_chunk(const PolarisSurfaceRecord *record,u32 index,PolarisSurfaceRecordChunk *out){
    if(!disjoint(record,sizeof(*record),out,sizeof(*out)))return false;
    k_memset(out,0,sizeof(*out));
    if(index>=POLARIS_SURFACE_RECORD_CHUNKS || !valid(record))return false;
    out->index=index;out->record_crc=record->crc;
    u32 offset=index*POLARIS_SURFACE_RECORD_CHUNK_WORDS;
    out->count=POLARIS_SURFACE_LOADS-offset;
    if(out->count>POLARIS_SURFACE_RECORD_CHUNK_WORDS)out->count=POLARIS_SURFACE_RECORD_CHUNK_WORDS;
    k_memcpy(out->words,record->words+offset,out->count*sizeof(u32));
    u32 crc=fold(fold(fold(~0U,out->index),out->count),out->record_crc);
    for(u32 n=0;n<out->count;++n)crc=fold(crc,out->words[n]);
    out->crc=~crc;return true;
}
bool polaris_surface_record_index(const char *text,u32 *out){
    if(!out)return false;*out=0;
    if(!text || !*text || (text[0]=='0' && text[1]))return false;
    u32 n=0;
    for(;*text;++text){
        if(*text<'0' || *text>'9')return false;
        n=n*10U+(u32)(*text-'0');
        if(n>=POLARIS_SURFACE_RECORD_CHUNKS)return false;
    }
    *out=n;return true;
}
