#include "scanout_memory_test.h"
#include "scanout_memory.h"
#include "lib.h"
#include "terminal.h"
/* These arenas are synthetic offsets only. Test cleanup clears its own CPU
 * fixtures, never a live GPU ledger. No provider, mapping or register access. */
static ScanoutMemoryArena a,b,copy;
static u32 failed_line;
#define CHECK(x) do{if(!(x)){failed_line=__LINE__;return false;}}while(0)
static void reset(void){k_memset(&a,0,sizeof(a));k_memset(&b,0,sizeof(b));k_memset(&copy,0,sizeof(copy));}
static bool empty(const void *p,usize size){for(usize n=0;n<size;++n)if(((const u8*)p)[n])return false;return true;}
static bool exclusion_and_alignment(void){
    reset();u64 id=99,one=0,two=0,imported=0;ScanoutMemoryView v;
    ScanoutMemoryRange holes[]={{24,8},{8,8},{12,12},{48,8}};
    CHECK(scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,holes,4));
    CHECK(a.exclusion_count==2 && a.exclusions[0].offset==8 && a.exclusions[0].bytes==24 &&
        a.exclusions[1].offset==48 && a.exclusions[1].bytes==8);
    CHECK(!scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(!scanout_memory_import(&a,7,2,&id) && !id);
    CHECK(scanout_memory_import(&a,32,4,&imported));
    CHECK(scanout_memory_allocate(&a,8,8,&one) && scanout_memory_lookup(&a,one,&v) && v.offset==0);
    CHECK(scanout_memory_allocate(&a,8,16,&two) && scanout_memory_lookup(&a,two,&v) && v.offset==64);
    CHECK(!scanout_memory_free(&a,imported));
    CHECK(scanout_memory_free(&a,one) && scanout_memory_free(&a,two));
    CHECK(scanout_memory_allocate(&a,12,4,&one) && scanout_memory_lookup(&a,one,&v) && v.offset==36);
    CHECK(!scanout_memory_allocate(&a,0,1,&id) && !id);
    CHECK(!scanout_memory_allocate(&a,1,3,&id) && !id);
    CHECK(!scanout_memory_allocate(&a,129,1,&id) && !id);
    CHECK(!scanout_memory_allocate(&a,1,0,&id) && !id);
    CHECK(!scanout_memory_import(&a,~0ULL,2,&id) && !id);
    CHECK(!scanout_memory_destroy(&a));
    reset();ScanoutMemoryRange bad={127,2};
    CHECK(!scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,&bad,1) && empty(&a,sizeof(a)));
    CHECK(!scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,0,1) && empty(&a,sizeof(a)));
    CHECK(!scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,&bad,17) && empty(&a,sizeof(a)));
    CHECK(!scanout_memory_init(&a,128,(ScanoutMemoryOrigin)3,0,0) && empty(&a,sizeof(a)));
    CHECK(!scanout_memory_init(&a,0,SCANOUT_MEMORY_OWNED,0,0) && empty(&a,sizeof(a)));
    CHECK(scanout_memory_init(&a,~0ULL,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(scanout_memory_import(&a,0,1,&imported));
    CHECK(scanout_memory_allocate(&a,(1ULL<<63)-1,1ULL<<63,&one));
    CHECK(scanout_memory_lookup(&a,one,&v) && v.offset==(1ULL<<63) && v.bytes==(1ULL<<63)-1);
    CHECK(!scanout_memory_allocate(&a,1,1ULL<<63,&id) && !id);
    CHECK(!scanout_memory_import(&a,~0ULL-7,8,&id) && !id);
    return true;
}
static bool pins_quarantine_and_imports(void){
    reset();u64 id,other,cpu,device,tmp=99;ScanoutMemoryView v;
    CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(scanout_memory_allocate(&a,1024,256,&id));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,17,&cpu));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_DEVICE_PIN,18,&device));
    CHECK(scanout_memory_lookup(&a,id,&v) && v.cpu_pins==1 && v.device_pins==1);
    CHECK(!scanout_memory_free(&a,id));
    CHECK(!scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_CPU_PIN,18));
    CHECK(!scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_DEVICE_PIN,17));
    CHECK(scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_free(&a,id));
    CHECK(scanout_memory_unpin(&a,id,device,SCANOUT_MEMORY_DEVICE_PIN,18));
    CHECK(scanout_memory_free(&a,id) && !scanout_memory_free(&a,id));
    CHECK(scanout_memory_allocate(&a,1024,256,&other) && other!=id);
    CHECK(!scanout_memory_unpin(&a,other,device,SCANOUT_MEMORY_DEVICE_PIN,18));
    CHECK(scanout_memory_pin(&a,other,SCANOUT_MEMORY_CPU_PIN,17,&cpu));
    CHECK(scanout_memory_pin(&a,other,SCANOUT_MEMORY_DEVICE_PIN,18,&device));
    CHECK(scanout_memory_quarantine(&a,other) && scanout_memory_quarantine(&a,other));
    CHECK(!scanout_memory_pin(&a,other,SCANOUT_MEMORY_CPU_PIN,17,&tmp) && !tmp);
    CHECK(!scanout_memory_pin(&a,other,SCANOUT_MEMORY_DEVICE_PIN,18,&tmp) && !tmp);
    CHECK(scanout_memory_unpin(&a,other,cpu,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_unpin(&a,other,device,SCANOUT_MEMORY_DEVICE_PIN,18));
    CHECK(!scanout_memory_free(&a,other) && !scanout_memory_destroy(&a));
    CHECK(scanout_memory_lookup(&a,other,&v) && v.state==SCANOUT_MEMORY_QUARANTINED && !v.cpu_pins && v.device_pins==1);
    CHECK(scanout_memory_allocate(&a,1024,256,&id) && scanout_memory_lookup(&a,id,&v) && v.offset==1024);
    CHECK(scanout_memory_quarantine(&a,id) && !scanout_memory_free(&a,id)); /* no pins is not reset proof */
    reset();CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_IMPORTED,0,0));
    CHECK(!scanout_memory_allocate(&a,1,1,&tmp) && !tmp);
    CHECK(scanout_memory_import(&a,0,4096,&id));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,17,&cpu));
    CHECK(scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_free(&a,id) && !scanout_memory_destroy(&a));
    CHECK(scanout_memory_quarantine(&a,id) && !scanout_memory_free(&a,id));
    reset();CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(scanout_memory_allocate(&a,32,1,&id) && scanout_memory_allocate(&a,32,1,&other));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,17,&cpu));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_DEVICE_PIN,18,&device));
    CHECK(scanout_memory_quarantine_arena(&a) && scanout_memory_quarantine_arena(&a));
    CHECK(scanout_memory_valid(&a) && a.closed);
    CHECK(!scanout_memory_allocate(&a,1,1,&tmp) && !tmp);
    CHECK(!scanout_memory_import(&a,100,1,&tmp) && !tmp);
    CHECK(!scanout_memory_pin(&a,other,SCANOUT_MEMORY_CPU_PIN,17,&tmp) && !tmp);
    CHECK(scanout_memory_unpin(&a,id,cpu,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_unpin(&a,id,device,SCANOUT_MEMORY_DEVICE_PIN,18));
    CHECK(!scanout_memory_free(&a,other) && !scanout_memory_destroy(&a));
    return true;
}
static bool malformed_ledger_refusals(void){
    reset();u64 id,ticket,out=99;ScanoutMemoryView v;
    CHECK(!scanout_memory_init(0,1,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(!scanout_memory_valid(0) && !scanout_memory_destroy(0));
    CHECK(!scanout_memory_allocate(0,1,1,&out) && !out);
    CHECK(!scanout_memory_import(0,0,1,&out) && !out);
    CHECK(!scanout_memory_lookup(0,1,&v) && empty(&v,sizeof(v)));
    CHECK(!scanout_memory_pin(0,1,SCANOUT_MEMORY_CPU_PIN,17,&out) && !out);
    CHECK(!scanout_memory_quarantine(0,1) && !scanout_memory_quarantine_arena(0));
    CHECK(!scanout_memory_unpin(0,1,1,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0));
    CHECK(scanout_memory_allocate(&a,32,1,&id));
    CHECK(!scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,0,&out) && !out);
    CHECK(!scanout_memory_pin(&a,id,(ScanoutMemoryPinKind)3,17,&out) && !out);
    CHECK(!scanout_memory_allocate(&a,1,1,0) && !scanout_memory_import(&a,100,1,0));
    CHECK(!scanout_memory_lookup(&a,id,0) && !scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,17,0));
    CHECK(scanout_memory_pin(&a,id,SCANOUT_MEMORY_CPU_PIN,17,&ticket));
    k_memcpy(&copy,&a,sizeof(copy));
    for(u32 n=0;n<12;++n){
        k_memcpy(&a,&copy,sizeof(a));
        if(n==0)a.exclusion_count=17;if(n==1)a.origin=3;if(n==2)a.closed=2;
        if(n==3)a.reserved=1;if(n==4)a.bytes=1;if(n==5)a.blocks[0].state=3;
        if(n==6)a.blocks[0].origin=3;if(n==7)a.blocks[1].bytes=1;
        if(n==8)a.pins[0].owner=0;if(n==9)a.pins[0].block=~0ULL;
        if(n==10)a.pins[0].reserved=1;if(n==11)a.exclusions[15].bytes=1;
        CHECK(!scanout_memory_valid(&a));
        CHECK(!scanout_memory_allocate(&a,1,1,&out) && !out);
        CHECK(!scanout_memory_lookup(&a,id,&v) && empty(&v,sizeof(v)));
        CHECK(!scanout_memory_free(&a,id) && !scanout_memory_destroy(&a));
        CHECK(!scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0));
    }
    k_memcpy(&a,&copy,sizeof(a));CHECK(scanout_memory_valid(&a));
    CHECK(scanout_memory_unpin(&a,id,ticket,SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(scanout_memory_free(&a,id) && scanout_memory_destroy(&a));
    return true;
}
static bool identities_capacity_and_aliases(void){
    reset();u64 ids[SCANOUT_MEMORY_BLOCKS],tickets[SCANOUT_MEMORY_PINS],tmp=99;ScanoutMemoryView v;
    CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0));u64 old_arena=a.id;
    CHECK(scanout_memory_init(&b,4096,SCANOUT_MEMORY_OWNED,0,0));
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)CHECK(scanout_memory_allocate(&a,1,1,&ids[n]));
    CHECK(!scanout_memory_allocate(&a,1,1,&tmp) && !tmp);
    CHECK(!scanout_memory_import(&a,100,1,&tmp) && !tmp);
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n)
        CHECK(scanout_memory_pin(&a,ids[0],SCANOUT_MEMORY_CPU_PIN,17,&tickets[n]));
    CHECK(!scanout_memory_pin(&a,ids[0],SCANOUT_MEMORY_CPU_PIN,17,&tmp) && !tmp);
    CHECK(!scanout_memory_free(&a,ids[0]));
    for(u32 n=0;n<SCANOUT_MEMORY_PINS;++n)
        CHECK(scanout_memory_unpin(&a,ids[0],tickets[n],SCANOUT_MEMORY_CPU_PIN,17));
    CHECK(!scanout_memory_free(&b,ids[0]));
    CHECK(!scanout_memory_lookup(&b,ids[0],&v) && empty(&v,sizeof(v)));
    k_memcpy(&copy,&a,sizeof(copy));CHECK(!scanout_memory_valid(&copy) && !scanout_memory_destroy(&copy));
    CHECK(!scanout_memory_allocate(&a,1,1,&a.id) && a.id==old_arena);
    CHECK(!scanout_memory_import(&a,100,1,&a.id) && a.id==old_arena);
    CHECK(!scanout_memory_pin(&a,ids[0],SCANOUT_MEMORY_CPU_PIN,17,&a.id) && a.id==old_arena);
    CHECK(!scanout_memory_lookup(&a,ids[0],(ScanoutMemoryView*)&a) && scanout_memory_valid(&a));
    for(u32 n=0;n<SCANOUT_MEMORY_BLOCKS;++n)CHECK(scanout_memory_free(&a,ids[n]));
    CHECK(scanout_memory_destroy(&a) && empty(&a,sizeof(a)));
    CHECK(scanout_memory_init(&a,4096,SCANOUT_MEMORY_OWNED,0,0) && a.id!=old_arena);
    CHECK(scanout_memory_allocate(&a,1,1,&tmp) && tmp!=ids[0]);
    CHECK(!scanout_memory_free(&a,ids[0]) && !scanout_memory_lookup(&a,ids[0],&v));
    CHECK(scanout_memory_free(&a,tmp) && scanout_memory_destroy(&a) && scanout_memory_destroy(&b));
    return true;
}
static u32 rng(u32 *s){*s=*s*1664525U+1013904223U;return *s;}
static bool independent_bitmap_replay(void){
    reset();u8 used[128];k_memset(used,0,sizeof(used));
    ScanoutMemoryRange holes[]={{3,8},{19,12},{76,5}};
    CHECK(scanout_memory_init(&a,128,SCANOUT_MEMORY_OWNED,holes,3));
    for(u32 n=0;n<3;++n)for(u64 i=holes[n].offset;i<holes[n].offset+holes[n].bytes;++i)used[i]=1;
    u64 imported;CHECK(scanout_memory_import(&a,90,4,&imported));for(u32 n=90;n<94;++n)used[n]=1;
    struct {u64 id;u32 at,bytes;} live[31];k_memset(live,0,sizeof(live));u32 seed=0x570;
    for(u32 step=0;step<5000;++step){
        u32 slot=rng(&seed)%31;
        if(live[slot].id){
            u64 stale=live[slot].id;CHECK(scanout_memory_free(&a,stale));
            for(u32 n=0;n<live[slot].bytes;++n)used[live[slot].at+n]=0;
            live[slot].id=0;CHECK(!scanout_memory_free(&a,stale));
        }else{
            u32 bytes=1+rng(&seed)%17,align=1U<<(rng(&seed)%5),expected=128;u64 id=99;
            for(u32 at=0;at+bytes<=128;++at){
                if(at%align)continue;bool free=true;
                for(u32 n=0;n<bytes;++n)if(used[at+n]){free=false;break;}
                if(free){expected=at;break;}
            }
            bool good=scanout_memory_allocate(&a,bytes,align,&id);
            CHECK(good==(expected!=128));
            if(good){
                ScanoutMemoryView v;CHECK(scanout_memory_lookup(&a,id,&v) && v.offset==expected && v.bytes==bytes);
                live[slot].id=id;live[slot].at=expected;live[slot].bytes=bytes;
                for(u32 n=0;n<bytes;++n)used[expected+n]=1;
            }else CHECK(!id);
        }
        CHECK(scanout_memory_valid(&a));
    }
    return true;
}
static bool imported_backing_cpu_lifetimes(void){
    /* Synthetic physical numbers: no mappings or device access in this unit. */
    static ScanoutMemoryBacking backing,other,moved;
    ScanoutMemoryCpuLease leases[63],copy,extra;ScanoutMemoryView v;
    k_memset(&backing,0,sizeof(backing));k_memset(&other,0,sizeof(other));
    k_memset(leases,0,sizeof(leases));k_memset(&extra,0,sizeof(extra));
    CHECK(!scanout_memory_backing_init(&backing,0,4096,true));
    CHECK(!scanout_memory_backing_init(&backing,4097,4096,true));
    CHECK(!scanout_memory_backing_init(&backing,4096,4095,true));
    CHECK(!scanout_memory_backing_init(&backing,~4095ULL,4096,true));
    CHECK(scanout_memory_backing_init(&backing,0x50000000,0x300000,true));
    CHECK(!scanout_memory_backing_release(&backing));
    CHECK(!scanout_memory_backing_init(&backing,0x50000000,0x300000,true));
    CHECK(scanout_memory_backing_init(&other,0x60000000,4096,false));
    k_memcpy(&moved,&backing,sizeof(moved));CHECK(!scanout_memory_backing_valid(&moved));
    CHECK(!scanout_memory_backing_allows(&backing,0x4FFFF000,4096,true));
    CHECK(!scanout_memory_backing_allows(&backing,0x502FF000,8192,true));
    CHECK(!scanout_memory_backing_allows(&backing,0x50000000,4096,false));
    CHECK(!scanout_memory_cpu_acquire(&backing,0x50000000,4096,true,0,&extra));
    CHECK(!scanout_memory_cpu_acquire(&backing,0x50000000,4096,true,17,(ScanoutMemoryCpuLease*)&backing));
    for(u32 n=0;n<63;++n){
        CHECK(scanout_memory_cpu_acquire(&backing,0x50000000+(u64)n*4096,4096,true,17+n,&leases[n]));
        CHECK(scanout_memory_cpu_valid(&leases[n],17+n));
    }
    CHECK(!scanout_memory_cpu_acquire(&backing,0x50000000,4096,true,17,&extra));
    CHECK(scanout_memory_lookup(&backing.arena,backing.block,&v) && v.cpu_pins==63 && v.device_pins==1);
    k_memcpy(&copy,&leases[0],sizeof(copy));CHECK(!scanout_memory_cpu_valid(&copy,17));
    CHECK(!scanout_memory_cpu_release(&copy,17) && !scanout_memory_cpu_release(&leases[0],18));
    u64 old=leases[0].ticket;leases[0].ticket=backing.device_pin;
    CHECK(!scanout_memory_cpu_release(&leases[0],17));leases[0].ticket=old;
    ScanoutMemoryBacking *saved=leases[0].backing;leases[0].backing=&other;
    CHECK(!scanout_memory_cpu_release(&leases[0],17));leases[0].backing=saved;
    CHECK(scanout_memory_backing_close(&backing) && scanout_memory_backing_close(&backing));
    CHECK(!scanout_memory_cpu_acquire(&backing,0x50000000,4096,true,17,&extra));
    for(u32 n=0;n<63;++n){CHECK(scanout_memory_cpu_release(&leases[n],17+n));CHECK(!scanout_memory_cpu_release(&leases[n],17+n));}
    CHECK(scanout_memory_lookup(&backing.arena,backing.block,&v) && !v.cpu_pins && v.device_pins==1);
    CHECK(!scanout_memory_free(&backing.arena,backing.block) && !scanout_memory_destroy(&backing.arena));
    CHECK(!scanout_memory_backing_release(&backing));
    CHECK(!scanout_memory_unpin(&backing.arena,backing.block,backing.device_pin,SCANOUT_MEMORY_DEVICE_PIN,backing.arena.id));
    /* Disposal belongs only to this synthetic metadata fixture. */
    k_memset(&backing,0,sizeof(backing));k_memset(&other,0,sizeof(other));k_memset(&moved,0,sizeof(moved));
    return true;
}
static bool owned_backing_cpu_lifetimes(void){
    /* Synthetic range only; physical ownership is supplied by the provider,
     * never inferred by the backing constructor or this arithmetic test. */
    static ScanoutMemoryBacking owned,saved,moved;
    ScanoutMemoryCpuLease leases[64],stale,extra;ScanoutMemoryView v;u64 device;
    k_memset(&owned,0,sizeof(owned));k_memset(leases,0,sizeof(leases));k_memset(&extra,0,sizeof(extra));
    CHECK(!scanout_memory_backing_release(0) && !scanout_memory_backing_release(&owned));
    CHECK(!scanout_memory_backing_init_owned(&owned,0,4096,false));
    CHECK(!scanout_memory_backing_init_owned(&owned,4097,4096,false));
    CHECK(!scanout_memory_backing_init_owned(&owned,4096,4095,false));
    CHECK(!scanout_memory_backing_init_owned(&owned,~4095ULL,4096,false));
    CHECK(empty(&owned,sizeof(owned)));
    CHECK(scanout_memory_backing_init_owned(&owned,0x60000000,8192,false));
    CHECK(!scanout_memory_backing_init_owned(&owned,0x60000000,8192,false));
    u64 arena=owned.arena.id,block=owned.block;
    CHECK(scanout_memory_lookup(&owned.arena,block,&v) && v.origin==SCANOUT_MEMORY_OWNED && !v.cpu_pins && !v.device_pins && !owned.device_pin);
    k_memcpy(&moved,&owned,sizeof(moved));CHECK(!scanout_memory_backing_release(&moved));
    CHECK(!scanout_memory_cpu_acquire(&owned,0x60000000,4096,true,17,&extra));
    CHECK(!scanout_memory_cpu_acquire(&owned,0x60001000,8192,false,17,&extra));
    for(u32 n=0;n<64;++n)CHECK(scanout_memory_cpu_acquire(&owned,0x60000000,4096,false,17+n,&leases[n]));
    CHECK(!scanout_memory_cpu_acquire(&owned,0x60000000,4096,false,17,&extra));
    k_memcpy(&saved,&owned,sizeof(saved));CHECK(!scanout_memory_backing_release(&owned));
    for(usize n=0;n<sizeof(owned);++n)CHECK(((u8*)&owned)[n]==((u8*)&saved)[n]);
    k_memcpy(&stale,&leases[0],sizeof(stale));stale.self=&stale;
    for(u32 n=0;n<64;++n)CHECK(scanout_memory_cpu_release(&leases[n],17+n));
    CHECK(scanout_memory_pin(&owned.arena,block,SCANOUT_MEMORY_DEVICE_PIN,99,&device));
    CHECK(!scanout_memory_backing_release(&owned));
    CHECK(!scanout_memory_unpin(&owned.arena,block,device,SCANOUT_MEMORY_DEVICE_PIN,98));
    CHECK(scanout_memory_unpin(&owned.arena,block,device,SCANOUT_MEMORY_DEVICE_PIN,99));
    CHECK(scanout_memory_backing_release(&owned) && empty(&owned,sizeof(owned)));
    CHECK(!scanout_memory_backing_release(&owned) && !scanout_memory_cpu_valid(&stale,17));
    CHECK(scanout_memory_backing_init_owned(&owned,0x60000000,8192,false));
    CHECK(owned.arena.id!=arena && owned.block!=block && !scanout_memory_cpu_release(&stale,17));
    CHECK(scanout_memory_cpu_acquire(&owned,0x60000000,4096,false,17,&extra));
    CHECK(extra.ticket!=stale.ticket && scanout_memory_cpu_valid(&extra,17) && !scanout_memory_cpu_valid(&stale,17));
    CHECK(scanout_memory_cpu_release(&extra,17) && scanout_memory_backing_release(&owned));
    CHECK(scanout_memory_backing_init_owned(&owned,0x60000000,8192,false));
    CHECK(scanout_memory_cpu_acquire(&owned,0x60000000,4096,false,17,&extra));
    CHECK(scanout_memory_backing_close(&owned) && !scanout_memory_backing_release(&owned));
    CHECK(scanout_memory_cpu_release(&extra,17));
    CHECK(!scanout_memory_cpu_acquire(&owned,0x60000000,4096,false,17,&extra));
    CHECK(!scanout_memory_backing_release(&owned) && scanout_memory_backing_valid(&owned));
    /* Disposal of synthetic metadata is not a production quarantine release. */
    k_memset(&owned,0,sizeof(owned));return true;
}
bool scanout_memory_contract_test(void){
    failed_line=0;
    bool ok=exclusion_and_alignment() && pins_quarantine_and_imports() &&
        identities_capacity_and_aliases() && malformed_ledger_refusals() && independent_bitmap_replay() &&
        imported_backing_cpu_lifetimes() && owned_backing_cpu_lifetimes();
    /* CPU-only fixture disposal is not a production unquarantine primitive. */
    reset();return ok;
}
void scanout_memory_test_run(void){
    bool ok=scanout_memory_contract_test();
    terminal_writeln("SCANOUT MEMORY: SYNTHETIC OFFSETS ONLY; NO PHYSICAL ALLOCATOR PROVIDER OR GPU IO.");
    if(!ok){terminal_write("  CONTRACT FAILURE LINE=");terminal_write_u64(failed_line);terminal_putchar('\n');}
    terminal_writeln(ok ? "  EXCLUSIONS / ALIGNMENT / STALE IDS / PINS / QUARANTINE / 5000 BITMAP STEPS: PASS" :
        "  EXCLUSIONS / ALIGNMENT / STALE IDS / PINS / QUARANTINE / 5000 BITMAP STEPS: FAILED");
    terminal_writeln(ok ? "SCANOUT MEMORY LIFETIME TEST: PASS" : "SCANOUT MEMORY LIFETIME TEST: FAILED");
    terminal_writeln(ok ? "IMPORTED BACKING / CPU LEASES / CACHE AND RANGE / PERMANENT DEVICE PIN: PASS" :
        "IMPORTED BACKING / CPU LEASES / CACHE AND RANGE / PERMANENT DEVICE PIN: FAILED");
    terminal_writeln(ok ? "OWNED BACKING / CPU AND DEVICE PIN REFUSALS / STALE GENERATIONS / QUARANTINE: PASS" :
        "OWNED BACKING / CPU AND DEVICE PIN REFUSALS / STALE GENERATIONS / QUARANTINE: FAILED");
}
