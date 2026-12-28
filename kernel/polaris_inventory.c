#include "polaris_inventory.h"
#include "lib.h"

_Static_assert(POLARIS_INVENTORY_SAMPLE==165U && POLARIS_INVENTORY_LOADS==342U,"Fixed reviewed inventory budget");
static bool disjoint(const void *a,usize an,const void *b,usize bn){
    usize x=(usize)a,y=(usize)b;
    return a && b && x<=~(usize)0-an && y<=~(usize)0-bn && (x+an<=y || y+bn<=x);
}
u32 polaris_inventory_crc(const u32 *v){
    if(!v)return 0;u32 crc=~0U;
    for(u32 word=0;word<POLARIS_INVENTORY_LOADS;++word)for(u32 byte=0;byte<4;++byte){
        crc^=(v[word]>>(8U*byte))&255U;
        for(u32 bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1U)?0xEDB88320U:0U);
    }
    return ~crc;
}
bool polaris_inventory_select(u32 index,PolarisInventoryRead *out){
    if(!out)return false;k_memset(out,0,sizeof(*out));
    if(index>=POLARIS_INVENTORY_LOADS)return false;
    if(index<6 || index>=POLARIS_INVENTORY_LOADS-6){
        out->kind=POLARIS_INVENTORY_CRTC;out->unit=index<6?index:index-(POLARIS_INVENTORY_LOADS-6);return true;
    }
    u32 f=(index-6)%POLARIS_INVENTORY_SAMPLE;
    if(f<4){out->kind=POLARIS_INVENTORY_MEMORY;out->field=f;}
    else if(f<29){out->kind=POLARIS_INVENTORY_VM;out->field=f-4;}
    else if(f<37){out->kind=POLARIS_INVENTORY_ENGINE;out->field=f-29;}
    else if(f<39){out->kind=POLARIS_INVENTORY_RESERVATION;out->field=f-37;}
    else{out->kind=POLARIS_INVENTORY_SURFACE;out->unit=(f-39)/POLARIS_SURFACE_FIELDS;out->field=(f-39)%POLARIS_SURFACE_FIELDS;}
    return true;
}
static void split(const u32 *v,u32 *reservation,u32 *surfaces,u32 *engines){
    for(u32 pipe=0;pipe<6;++pipe){
        reservation[pipe]=surfaces[pipe]=engines[pipe]=v[pipe];
        reservation[18+pipe]=surfaces[POLARIS_SURFACE_LOADS-6+pipe]=engines[POLARIS_ENGINE_LOADS-6+pipe]=v[POLARIS_INVENTORY_LOADS-6+pipe];
    }
    for(u32 sample=0;sample<2;++sample){
        const u32 *s=v+6+sample*POLARIS_INVENTORY_SAMPLE;
        k_memcpy(reservation+6+sample*6,s,4*sizeof(u32));
        k_memcpy(reservation+10+sample*6,s+37,2*sizeof(u32));
        k_memcpy(surfaces+6+sample*POLARIS_SURFACE_SAMPLE,s,4*sizeof(u32));
        k_memcpy(surfaces+10+sample*POLARIS_SURFACE_SAMPLE,s+39,6*POLARIS_SURFACE_FIELDS*sizeof(u32));
        k_memcpy(engines+6+sample*POLARIS_ENGINE_SAMPLE_FIELDS,s,POLARIS_ENGINE_SAMPLE_FIELDS*sizeof(u32));
    }
}
static bool prefix(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,u32 index){
    if(index==6)return polaris_vm_prefix(v) && polaris_reservation_prefix_admitted(v);
    for(u32 sample=0;sample<2;++sample){
        u32 start=6+sample*POLARIS_INVENTORY_SAMPLE;
        if(index==start+4){
            u32 memory[8];PolarisMemoryMap decoded;
            k_memcpy(memory,v+6,4*sizeof(u32));k_memcpy(memory+4,v+start,4*sizeof(u32));
            return polaris_memory_map_decode(boot,bar,memory,&decoded);
        }
        if(index==start+29){
            u32 engine[POLARIS_ENGINE_LOADS];k_memset(engine,0,sizeof(engine));
            k_memcpy(engine+10,v+10,POLARIS_VM_FIELDS*sizeof(u32));
            k_memcpy(engine+10+POLARIS_ENGINE_SAMPLE_FIELDS,v+start+4,POLARIS_VM_FIELDS*sizeof(u32));
            return polaris_engine_vm_prefix(engine,sample!=0);
        }
    }
    return true;
}
bool polaris_inventory_collect(const BootInfo *boot,const BootDisplayBar *bar,const PolarisInventoryIo *io,u32 *v,u32 *attempts){
    if(!v || !attempts || !disjoint(v,POLARIS_INVENTORY_LOADS*sizeof(u32),attempts,sizeof(*attempts)) ||
        (boot && !disjoint(v,POLARIS_INVENTORY_LOADS*sizeof(u32),boot,sizeof(*boot))) ||
        (bar && !disjoint(v,POLARIS_INVENTORY_LOADS*sizeof(u32),bar,sizeof(*bar))) ||
        (io && !disjoint(v,POLARIS_INVENTORY_LOADS*sizeof(u32),io,sizeof(*io))))return false;
    /* Attempt count must not overwrite a descriptor before validation. */
    if((boot && !disjoint(attempts,sizeof(*attempts),boot,sizeof(*boot))) ||
       (bar && !disjoint(attempts,sizeof(*attempts),bar,sizeof(*bar))) ||
       (io && !disjoint(attempts,sizeof(*attempts),io,sizeof(*io))))return false;
    *attempts=0;k_memset(v,0,POLARIS_INVENTORY_LOADS*sizeof(u32));
    if(!boot || !bar || !io || !io->admit || !io->read)return false;
    for(u32 index=0;index<POLARIS_INVENTORY_LOADS;++index){
        PolarisInventoryRead read;
        if(!prefix(boot,bar,v,index) || !io->admit(io->context) || !polaris_inventory_select(index,&read))goto fail;
        ++*attempts;
        if(!io->read(io->context,&read,&v[index]) || v[index]==~0U)goto fail;
    }
    if(io->admit(io->context))return true;
fail:k_memset(v,0,POLARIS_INVENTORY_LOADS*sizeof(u32));return false;
}
bool polaris_inventory_decode(const BootInfo *boot,const BootDisplayBar *bar,const u32 *v,const u64 *rom,u32 bytes,PolarisMemoryPlan *out){
    if(!out || (v && !disjoint(out,sizeof(*out),v,POLARIS_INVENTORY_LOADS*sizeof(u32))))return false;
    /* The planner handles descriptor/ROM output aliases without writing. */
    if((boot && !disjoint(out,sizeof(*out),boot,sizeof(*boot))) ||
       (bar && !disjoint(out,sizeof(*out),bar,sizeof(*bar))) ||
       (rom && !disjoint(out,sizeof(*out),rom,POLARIS_ROM_MEMORY_WORDS*sizeof(u64))))return false;
    k_memset(out,0,sizeof(*out));if(!v)return false;
    u32 reservation[POLARIS_RESERVATION_LOADS],surfaces[POLARIS_SURFACE_LOADS],engines[POLARIS_ENGINE_LOADS];
    split(v,reservation,surfaces,engines);
    return polaris_memory_plan_build(boot,bar,reservation,surfaces,engines,rom,bytes,out);
}

static bool record_valid(const PolarisInventoryRecord *r){
    return r && r->self==r && r->published && r->crc==polaris_inventory_crc(r->words);
}
bool polaris_inventory_record_publish(PolarisInventoryRecord *r,const u32 *words,u32 count){
    if(count!=POLARIS_INVENTORY_LOADS || !disjoint(r,sizeof(*r),words,sizeof(r->words)))return false;
    for(usize n=0;n<sizeof(*r);++n)if(((const u8*)r)[n])return false;
    k_memcpy(r->words,words,sizeof(r->words));r->crc=polaris_inventory_crc(r->words);
    r->self=r;r->published=true;return true;
}
bool polaris_inventory_record_info(const PolarisInventoryRecord *r,PolarisInventoryRecordInfo *out){
    if(!disjoint(r,sizeof(*r),out,sizeof(*out)))return false;
    k_memset(out,0,sizeof(*out));if(!record_valid(r))return false;
    out->words=POLARIS_INVENTORY_LOADS;out->chunks=POLARIS_INVENTORY_CHUNKS;out->crc=r->crc;return true;
}
static u32 record_fold(u32 crc,u32 word){
    for(u32 byte=0;byte<4;++byte){
        crc^=(word>>(8U*byte))&255U;
        for(u32 bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1U)?0xEDB88320U:0U);
    }
    return crc;
}
bool polaris_inventory_record_chunk(const PolarisInventoryRecord *r,u32 index,PolarisInventoryRecordChunk *out){
    if(!disjoint(r,sizeof(*r),out,sizeof(*out)))return false;
    k_memset(out,0,sizeof(*out));if(index>=POLARIS_INVENTORY_CHUNKS || !record_valid(r))return false;
    out->index=index;out->record_crc=r->crc;
    u32 offset=index*POLARIS_INVENTORY_CHUNK_WORDS;
    out->count=POLARIS_INVENTORY_LOADS-offset;
    if(out->count>POLARIS_INVENTORY_CHUNK_WORDS)out->count=POLARIS_INVENTORY_CHUNK_WORDS;
    k_memcpy(out->words,r->words+offset,out->count*sizeof(u32));
    u32 crc=record_fold(record_fold(record_fold(~0U,index),out->count),out->record_crc);
    for(u32 n=0;n<out->count;++n)crc=record_fold(crc,out->words[n]);
    out->crc=~crc;return true;
}
bool polaris_inventory_record_index(const char *text,u32 *out){
    if(!out)return false;*out=0;
    if(!text || !*text || (text[0]=='0' && text[1]))return false;
    u32 n=0;
    for(;*text;++text){
        if(*text<'0' || *text>'9')return false;
        n=n*10U+(u32)(*text-'0');
        if(n>=POLARIS_INVENTORY_CHUNKS)return false;
    }
    *out=n;return true;
}
