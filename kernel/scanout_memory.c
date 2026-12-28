#include "scanout_memory.h"
#include "lib.h"
_Static_assert(sizeof(ScanoutMemoryArena)<=4096,"bounded retained metadata");
static u64 next_identity=1;
/* Never reset across arena destruction/reinitialization. Saturation refuses
 * rather than wrapping into an old arena, block or pin identity. */
static u64 identity(void) {
    u64 n=__atomic_load_n(&next_identity,__ATOMIC_RELAXED);
    while(n && n!=~0ULL) {
        if(__atomic_compare_exchange_n(&next_identity,&n,n+1,false,__ATOMIC_RELAXED,__ATOMIC_RELAXED))return n;
    }
    return 0;
}
static bool range(u64 limit,u64 offset,u64 bytes){return bytes && offset<=limit && bytes<=limit-offset;}
static bool overlap(u64 a,u64 as,u64 b,u64 bs){return a<b+bs && b<a+as;}
static bool output_safe(const ScanoutMemoryArena *a,const void *out,usize bytes){
    if(!out)return false;
    usize p=(usize)out,s=(usize)a;
    if(p>~(usize)0-bytes)return false;
    return !a || (s<=~(usize)0-sizeof(*a) && (p+bytes<=s || s+sizeof(*a)<=p));
}
static const ScanoutMemoryBlock *find(const ScanoutMemoryArena *a,u64 id){
    if(!id)return 0;
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(a->blocks[n].id==id)return &a->blocks[n];
    return 0;
}
bool scanout_memory_valid(const ScanoutMemoryArena *a){
    if(!a || a->self!=a || !a->id || !a->bytes ||
        (a->origin!=SCANOUT_MEMORY_IMPORTED && a->origin!=SCANOUT_MEMORY_OWNED) ||
        a->exclusion_count>SCANOUT_MEMORY_EXCLUSIONS || a->closed>1 || a->reserved)return false;
    for(u32 n=0;n<SCANOUT_MEMORY_EXCLUSIONS;++n){
        const ScanoutMemoryRange *x=&a->exclusions[n];
        if(n>=a->exclusion_count){if(x->offset || x->bytes)return false;continue;}
        if(!range(a->bytes,x->offset,x->bytes) ||
            (n && a->exclusions[n-1].offset+a->exclusions[n-1].bytes>=x->offset))return false;
    }
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n){
        const ScanoutMemoryBlock *b=&a->blocks[n];
        if(!b->id){if(b->offset || b->bytes || b->origin || b->state)return false;continue;}
        if(b->id==a->id || !range(a->bytes,b->offset,b->bytes) ||
            (b->origin!=SCANOUT_MEMORY_IMPORTED && b->origin!=SCANOUT_MEMORY_OWNED) ||
            (b->state!=SCANOUT_MEMORY_LIVE && b->state!=SCANOUT_MEMORY_QUARANTINED) ||
            (a->closed && b->state!=SCANOUT_MEMORY_QUARANTINED) ||
            (a->origin==SCANOUT_MEMORY_IMPORTED && b->origin!=SCANOUT_MEMORY_IMPORTED))return false;
        for(u32 i=0;i<a->exclusion_count;++i)
            if(overlap(b->offset,b->bytes,a->exclusions[i].offset,a->exclusions[i].bytes))return false;
        for(u32 i=0;i<n;++i)if(a->blocks[i].id && (a->blocks[i].id==b->id ||
            overlap(b->offset,b->bytes,a->blocks[i].offset,a->blocks[i].bytes)))return false;
    }
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n){
        const ScanoutMemoryPin *p=&a->pins[n];
        if(!p->id){if(p->block || p->owner || p->kind || p->reserved)return false;continue;}
        if(!p->owner || p->reserved || p->id==a->id || find(a,p->id) || !find(a,p->block) ||
            (p->kind!=SCANOUT_MEMORY_CPU_PIN && p->kind!=SCANOUT_MEMORY_DEVICE_PIN))return false;
        for(u32 i=0;i<n;++i)if(a->pins[i].id==p->id)return false;
    }
    return true;
}
bool scanout_memory_init(ScanoutMemoryArena *a,u64 bytes,ScanoutMemoryOrigin origin,
    const ScanoutMemoryRange *x,u32 count){
    if(!a || !bytes || (origin!=SCANOUT_MEMORY_IMPORTED && origin!=SCANOUT_MEMORY_OWNED) ||
        count>SCANOUT_MEMORY_EXCLUSIONS || (count && !x))return false;
    for(usize n=0;n<sizeof(*a);++n)if(((const u8*)a)[n])return false;
    ScanoutMemoryRange sorted[SCANOUT_MEMORY_EXCLUSIONS];u32 used=0;
    for(u32 n=0;n<count;++n){
        if(!range(bytes,x[n].offset,x[n].bytes))return false;
        u32 at=n;
        while(at && sorted[at-1].offset>x[n].offset){sorted[at]=sorted[at-1];--at;}
        sorted[at]=x[n];
    }
    for(u32 n=0;n<count;++n){
        if(used && sorted[n].offset<=sorted[used-1].offset+sorted[used-1].bytes){
            u64 end=sorted[n].offset+sorted[n].bytes;
            if(end>sorted[used-1].offset+sorted[used-1].bytes)sorted[used-1].bytes=end-sorted[used-1].offset;
        }else sorted[used++]=sorted[n];
    }
    u64 id=identity();if(!id)return false;
    a->self=a;a->id=id;a->bytes=bytes;a->origin=origin;a->exclusion_count=used;
    for(u32 n=0;n<used;++n)a->exclusions[n]=sorted[n];
    return true;
}
static bool available(const ScanoutMemoryArena *a,u64 offset,u64 bytes){
    if(!range(a->bytes,offset,bytes))return false;
    for(u32 n=0;n<a->exclusion_count;++n)
        if(overlap(offset,bytes,a->exclusions[n].offset,a->exclusions[n].bytes))return false;
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(a->blocks[n].id &&
        overlap(offset,bytes,a->blocks[n].offset,a->blocks[n].bytes))return false;
    return true;
}
static bool insert(ScanoutMemoryArena *a,u64 offset,u64 bytes,u32 origin,u64 *out){
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(!a->blocks[n].id){
        u64 id=identity();if(!id)return false;
        a->blocks[n]=(ScanoutMemoryBlock){id,offset,bytes,origin,SCANOUT_MEMORY_LIVE};*out=id;return true;
    }
    return false;
}
bool scanout_memory_import(ScanoutMemoryArena *a,u64 offset,u64 bytes,u64 *out){
    if(!output_safe(a,out,sizeof(*out)))return false;*out=0;
    return scanout_memory_valid(a) && !a->closed && available(a,offset,bytes) && insert(a,offset,bytes,SCANOUT_MEMORY_IMPORTED,out);
}
bool scanout_memory_allocate(ScanoutMemoryArena *a,u64 bytes,u64 align,u64 *out){
    if(!output_safe(a,out,sizeof(*out)))return false;*out=0;
    if(!scanout_memory_valid(a) || a->closed || a->origin!=SCANOUT_MEMORY_OWNED || !bytes || bytes>a->bytes ||
        !align || (align&(align-1)))return false;
    u64 at=0;
    /* Every unsuccessful pass crosses at least one distinct occupied interval.
     * Quarantined and imported blocks remain occupied, even without pins. */
    for(u32 step=0;step<=SCANOUT_MEMORY_EXCLUSIONS+SCANOUT_MEMORY_BLOCKS;++step){
        if(at>~0ULL-(align-1))return false;
        at=(at+align-1)&~(align-1);
        if(!range(a->bytes,at,bytes))return false;
        u64 next=at;
        for(u32 n=0;n<a->exclusion_count;++n){
            ScanoutMemoryRange x=a->exclusions[n];
            if(overlap(at,bytes,x.offset,x.bytes) && x.offset+x.bytes>next)next=x.offset+x.bytes;
        }
        for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n){
            ScanoutMemoryBlock x=a->blocks[n];
            if(x.id && overlap(at,bytes,x.offset,x.bytes) && x.offset+x.bytes>next)next=x.offset+x.bytes;
        }
        if(next==at)return insert(a,at,bytes,SCANOUT_MEMORY_OWNED,out);
        at=next;
    }
    return false;
}
bool scanout_memory_lookup(const ScanoutMemoryArena *a,u64 id,ScanoutMemoryView *out){
    if(!output_safe(a,out,sizeof(*out)))return false;k_memset(out,0,sizeof(*out));
    if(!scanout_memory_valid(a))return false;
    const ScanoutMemoryBlock *b=find(a,id);if(!b)return false;
    out->arena_id=a->id;out->id=id;out->offset=b->offset;out->bytes=b->bytes;out->origin=b->origin;out->state=b->state;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n)if(a->pins[n].id && a->pins[n].block==id){
        if(a->pins[n].kind==SCANOUT_MEMORY_CPU_PIN)++out->cpu_pins;else ++out->device_pins;
    }
    return true;
}
bool scanout_memory_free(ScanoutMemoryArena *a,u64 id){
    ScanoutMemoryView v;
    if(!scanout_memory_lookup(a,id,&v) || v.origin!=SCANOUT_MEMORY_OWNED ||
        v.state!=SCANOUT_MEMORY_LIVE || v.cpu_pins || v.device_pins)return false;
    k_memset((void*)find(a,id),0,sizeof(ScanoutMemoryBlock));return true;
}
bool scanout_memory_pin(ScanoutMemoryArena *a,u64 id,ScanoutMemoryPinKind kind,u64 owner,u64 *out){
    if(!output_safe(a,out,sizeof(*out)))return false;*out=0;
    if(!scanout_memory_valid(a) || a->closed || !owner || (kind!=SCANOUT_MEMORY_CPU_PIN && kind!=SCANOUT_MEMORY_DEVICE_PIN))return false;
    const ScanoutMemoryBlock *b=find(a,id);if(!b || b->state!=SCANOUT_MEMORY_LIVE)return false;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n)if(!a->pins[n].id){
        u64 ticket=identity();if(!ticket)return false;
        a->pins[n]=(ScanoutMemoryPin){ticket,id,owner,kind,0};*out=ticket;return true;
    }
    return false;
}
bool scanout_memory_unpin(ScanoutMemoryArena *a,u64 id,u64 ticket,ScanoutMemoryPinKind kind,u64 owner){
    if(!scanout_memory_valid(a) || !ticket || !owner)return false;
    const ScanoutMemoryBlock *b=find(a,id);if(!b ||
        (b->state==SCANOUT_MEMORY_QUARANTINED && kind!=SCANOUT_MEMORY_CPU_PIN))return false;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n){
        ScanoutMemoryPin *p=&a->pins[n];
        if(p->id==ticket && p->block==id && p->owner==owner && p->kind==(u32)kind){
            k_memset(p,0,sizeof(*p));return true;
        }
    }
    return false;
}
bool scanout_memory_quarantine(ScanoutMemoryArena *a,u64 id){
    if(!scanout_memory_valid(a))return false;
    ScanoutMemoryBlock *b=(ScanoutMemoryBlock*)find(a,id);if(!b)return false;
    b->state=SCANOUT_MEMORY_QUARANTINED;return true;
}
bool scanout_memory_quarantine_arena(ScanoutMemoryArena *a){
    if(!scanout_memory_valid(a))return false;
    a->closed=1;
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(a->blocks[n].id)a->blocks[n].state=SCANOUT_MEMORY_QUARANTINED;
    return true;
}
bool scanout_memory_destroy(ScanoutMemoryArena *a){
    if(!scanout_memory_valid(a) || a->closed)return false;
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(a->blocks[n].id)return false;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n)if(a->pins[n].id)return false;
    k_memset(a,0,sizeof(*a));return true;
}

static bool page_range(u64 physical,u64 bytes){
    return physical && bytes && !(physical&4095ULL) && !(bytes&4095ULL) && physical<=~0ULL-bytes;
}
bool scanout_memory_backing_valid(const ScanoutMemoryBacking *b){
    if(!b || !page_range(b->physical_base,b->bytes) || b->arena.bytes!=b->bytes ||
        b->arena.exclusion_count)return false;
    ScanoutMemoryView v;
    if(!scanout_memory_lookup(&b->arena,b->block,&v) || v.offset || v.bytes!=b->bytes ||
        v.origin!=b->arena.origin)return false;
    u32 blocks=0;
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)if(b->arena.blocks[n].id)++blocks;
    if(blocks!=1)return false;
    /* Owned backing starts without device exposure. Any later device pins are
     * explicit kernel ledger entries; release cannot erase them. Imported
     * backing retains exactly its original permanent device pin. */
    if(v.origin==SCANOUT_MEMORY_OWNED)return !b->device_pin;
    if(v.origin!=SCANOUT_MEMORY_IMPORTED || v.device_pins!=1)return false;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n){
        const ScanoutMemoryPin *p=&b->arena.pins[n];
        if(p->id==b->device_pin)return p->block==b->block &&
            p->owner==b->arena.id && p->kind==SCANOUT_MEMORY_DEVICE_PIN;
    }
    return false;
}
bool scanout_memory_backing_init(ScanoutMemoryBacking *b,u64 physical,u64 bytes,bool uncached){
    if(!b || !page_range(physical,bytes))return false;
    for(usize n=0;n<sizeof(*b);++n)if(((const u8*)b)[n])return false;
    /* No physical access occurs here. Identity exhaustion may leave retained
     * metadata, which must not be reused as another import. */
    if(!scanout_memory_init(&b->arena,bytes,SCANOUT_MEMORY_IMPORTED,0,0))return false;
    b->physical_base=physical;b->bytes=bytes;b->uncached=uncached;
    return scanout_memory_import(&b->arena,0,bytes,&b->block) &&
        scanout_memory_pin(&b->arena,b->block,SCANOUT_MEMORY_DEVICE_PIN,b->arena.id,&b->device_pin) &&
        scanout_memory_backing_valid(b);
}
bool scanout_memory_backing_init_owned(ScanoutMemoryBacking *b,u64 physical,u64 bytes,bool uncached){
    if(!b || !page_range(physical,bytes))return false;
    for(usize n=0;n<sizeof(*b);++n)if(((const u8*)b)[n])return false;
    if(!scanout_memory_init(&b->arena,bytes,SCANOUT_MEMORY_OWNED,0,0))return false;
    b->physical_base=physical;b->bytes=bytes;b->uncached=uncached;
    return scanout_memory_allocate(&b->arena,bytes,4096,&b->block) && scanout_memory_backing_valid(b);
}
bool scanout_memory_backing_release(ScanoutMemoryBacking *b){
    ScanoutMemoryView v;
    if(!scanout_memory_backing_valid(b) || b->arena.origin!=SCANOUT_MEMORY_OWNED ||
        b->arena.closed || !scanout_memory_lookup(&b->arena,b->block,&v) ||
        v.state!=SCANOUT_MEMORY_LIVE || v.cpu_pins || v.device_pins)return false;
    /* Under caller serialization, validated single-block metadata and zero
     * pins make both remaining operations infallible; neither frees frames. */
    if(!scanout_memory_free(&b->arena,b->block) || !scanout_memory_destroy(&b->arena))return false;
    k_memset(b,0,sizeof(*b));return true;
}
bool scanout_memory_backing_allows(const ScanoutMemoryBacking *b,u64 physical,u64 bytes,bool uncached){
    return scanout_memory_backing_valid(b) && !b->arena.closed && page_range(physical,bytes) &&
        b->uncached==uncached && physical>=b->physical_base &&
        range(b->bytes,physical-b->physical_base,bytes);
}
static bool lease_disjoint(const ScanoutMemoryBacking *b,const ScanoutMemoryCpuLease *l){
    if(!l)return false;
    usize at=(usize)l,base=(usize)b;
    return at<=~(usize)0-sizeof(*l) && (!b || (base<=~(usize)0-sizeof(*b) &&
        (at+sizeof(*l)<=base || base+sizeof(*b)<=at)));
}
bool scanout_memory_cpu_acquire(ScanoutMemoryBacking *b,u64 physical,u64 bytes,
    bool uncached,u64 owner,ScanoutMemoryCpuLease *l){
    if(!lease_disjoint(b,l))return false;
    for(usize n=0;n<sizeof(*l);++n)if(((const u8*)l)[n])return false;
    if(!owner || !scanout_memory_backing_allows(b,physical,bytes,uncached))return false;
    u64 ticket;
    if(!scanout_memory_pin(&b->arena,b->block,SCANOUT_MEMORY_CPU_PIN,owner,&ticket))return false;
    l->self=l;l->backing=b;l->arena_id=b->arena.id;l->block=b->block;l->ticket=ticket;
    l->owner=owner;l->physical_base=physical;l->bytes=bytes;
    return true;
}
bool scanout_memory_cpu_valid(const ScanoutMemoryCpuLease *l,u64 owner){
    if(!l || l->self!=l || !owner || l->owner!=owner || !l->ticket ||
        !lease_disjoint(l->backing,l) || !scanout_memory_backing_valid(l->backing))return false;
    const ScanoutMemoryBacking *b=l->backing;
    if(l->arena_id!=b->arena.id || l->block!=b->block || !page_range(l->physical_base,l->bytes) ||
        l->physical_base<b->physical_base || !range(b->bytes,l->physical_base-b->physical_base,l->bytes))return false;
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n){
        const ScanoutMemoryPin *p=&b->arena.pins[n];
        if(p->id==l->ticket)return p->owner==owner && p->block==l->block && p->kind==SCANOUT_MEMORY_CPU_PIN;
    }
    return false;
}
bool scanout_memory_cpu_release(ScanoutMemoryCpuLease *l,u64 owner){
    if(!scanout_memory_cpu_valid(l,owner) ||
        !scanout_memory_unpin(&l->backing->arena,l->block,l->ticket,SCANOUT_MEMORY_CPU_PIN,owner))return false;
    k_memset(l,0,sizeof(*l));return true;
}
bool scanout_memory_backing_close(ScanoutMemoryBacking *b){
    return scanout_memory_backing_valid(b) && scanout_memory_quarantine_arena(&b->arena);
}
