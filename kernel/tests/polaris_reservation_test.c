#include "polaris_reservation_test.h"
#include "polaris_reservation.h"
#include "scanout_memory.h"
#include "lib.h"
static void fixture(BootInfo *b,BootDisplayBar *bar,u32 v[24],u64 rom[5]){
    k_memset(b,0,sizeof(*b));b->framebuffer_base=0x50000000;b->framebuffer_size=0x300000;
    k_memset(bar,0,sizeof(*bar));bar->base=0x50000000;bar->size=0x10000000;bar->flags=15;
    k_memset(v,0,24*sizeof(*v));v[0]=v[18]=0x80410311;
    for(u32 base=6;base<=12;base+=6){
        v[base]=0xF5FFF400;v[base+1]=0xF4000000;v[base+2]=8192;v[base+5]=0x4000300;
    }
    rom[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;rom[1]=32ULL<<48;
    rom[2]=rom[3]=0;rom[4]=32768;
}
static void firmware(u64 rom[5],u32 offset_kib,u32 bytes_kib){
    rom[1]=(32ULL<<48)|((u64)bytes_kib<<32)|offset_kib;
    rom[2]=(u64)offset_kib*1024;rom[3]=(u64)bytes_kib*1024;
}
static void driver(u64 rom[5],u32 kib){
    rom[1]=(rom[1]&0x0000FFFFFFFFFFFFULL)|((u64)kib<<48);rom[4]=(u64)kib*1024;
}
/* Independent page oracle: mark raw-range intersections, then enumerate free
 * pages with literal 16 MiB start boundaries. No normalized plan is reused. */
static bool page_oracle(void){
    BootInfo b;BootDisplayBar bar;u32 v[24];u64 rom[5];PolarisReservationPlan p;
    u32 seed=0x5702310U;
    for(u32 run=0;run<256;++run){
        fixture(&b,&bar,v,rom);seed=seed*1664525U+1013904223U;
        u32 request=1+((seed>>8)&63),fw_start=run%3?64+(seed&0x3FFBFU):0;
        u32 fw_size=run%5?(seed>>18)&0x3FFFU:0;
        firmware(rom,fw_start,fw_size);driver(rom,request);
        b.framebuffer_base+=(u64)(run%25)*0x100000;
        if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p))return false;
        u64 low=(u64)(run%25)*0x100000+0x300000;if(low<0x900000)low=0x900000;
        u64 ds=fw_start?(u64)(fw_start-request)*1024:0x10000000ULL-(u64)request*1024;
        u64 fs=(u64)fw_start*1024,fe=fs+(u64)fw_size*1024,de=ds+(u64)request*1024;
        u64 first=~0ULL,best=0,best_offset=0;
        for(u32 page=0;page<=65536;++page){
            u64 x=(u64)page*4096;
            bool occupied=page==65536 || x<low ||
                (fw_size && x<fe && fs<x+4096) || (x<de && ds<x+4096);
            if(occupied){
                if(first!=~0ULL && x-first>best){best=x-first;best_offset=first;}
                first=~0ULL;
            }else if(first==~0ULL && page%4096==0)first=x;
        }
        if(p.candidate_offset!=best_offset || p.candidate_bytes!=best ||
           p.driver_offset!=ds || p.exclusion_count>3 || p.blockers!=7)return false;
        for(u32 i=0;i<p.exclusion_count;++i){
            const PolarisReservationRange *x=&p.exclusions[i];
            if(!x->bytes || ((x->offset|x->bytes)&4095) ||
               (i && p.exclusions[i-1].offset+p.exclusions[i-1].bytes>=x->offset) ||
               (best && x->offset<best_offset+best && best_offset<x->offset+x->bytes))return false;
        }
    }
    return true;
}
bool polaris_reservation_test(void){
    BootInfo b;BootDisplayBar bar;u32 v[24];u64 rom[5];PolarisReservationPlan p;
    fixture(&b,&bar,v,rom);
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) ||
       p.pre_os_bytes!=0x300000 || p.low_reserved_bytes!=0x900000 ||
       p.candidate_offset!=0x1000000 || p.candidate_bytes!=0xEFF8000 ||
       p.driver_offset!=0xFFF8000 || p.driver_rule!=POLARIS_DRIVER_ACCESS_APERTURE_TAIL ||
       p.exclusion_count!=2 || p.exclusions[1].offset!=0xFFF8000 || p.exclusions[1].bytes!=32768 ||
       p.blockers!=7 || p.driver_request_bytes!=32768 || p.memory.installed_bytes!=0x200000000ULL)return false;
    /* Replay v49's actual inactive CRTC control words; the existing literals
     * above are synthetic. Matching this old snapshot grants no live access. */
    for(u32 i=1;i<6;++i)v[i]=v[18+i]=0x80400310;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) ||
       p.driver_offset!=0xFFF8000 || p.candidate_bytes!=0xEFF8000 || p.blockers!=7)return false;
    v[10]=v[16]=1;v[11]=v[17]=0;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.pre_os_bytes!=0x900000)return false;
    fixture(&b,&bar,v,rom);v[11]=v[17]=0x10001000;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.low_reserved_bytes!=0x4000000 || p.candidate_offset!=0x4000000)return false;
    fixture(&b,&bar,v,rom);v[11]=v[17]=0x3FFF3FFF;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.candidate_offset || p.candidate_bytes)return false;
    fixture(&b,&bar,v,rom);firmware(rom,0x10000,0x8000); /* 64..96 MiB */
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.candidate_offset!=0x6000000 || p.candidate_bytes!=0xA000000)return false;
    firmware(rom,0,0xFFFF); /* Firmware almost covers visible aperture. */
    bar.size=0x4000000;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.candidate_bytes || p.candidate_offset)return false;
    fixture(&b,&bar,v,rom);firmware(rom,0x7FC000,32); /* Retained high-VRAM declaration. */
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.candidate_offset!=0x1000000 || p.candidate_bytes!=0xF000000)return false;
    /* KB requests reserve whole pages; zero request adds no invented block. */
    fixture(&b,&bar,v,rom);driver(rom,1);
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.driver_offset!=0xFFFFC00 ||
       p.exclusions[1].offset!=0xFFFF000 || p.exclusions[1].bytes!=4096 || p.candidate_bytes!=0xEFFF000)return false;
    driver(rom,0);
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.driver_offset || p.driver_rule ||
       p.exclusion_count!=1 || p.blockers!=3 || p.candidate_bytes!=0xF000000)return false;
    fixture(&b,&bar,v,rom);firmware(rom,0x10000,0x8000);
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) ||
       p.driver_rule!=POLARIS_DRIVER_ACCESS_BEFORE_FIRMWARE || p.driver_offset!=0x3FF8000 ||
       p.exclusions[1].offset!=0x3FF8000 || p.exclusions[1].bytes!=0x2008000)return false;
    /* 2 GiB inclusive uses VRAM end; the next 16 MiB unit uses aperture end. */
    fixture(&b,&bar,v,rom);v[6]=v[12]=0xF47FF400;v[8]=v[14]=2048;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.driver_offset!=0x7FFF8000 ||
       p.driver_rule!=POLARIS_DRIVER_ACCESS_VRAM_TAIL || p.candidate_bytes!=0xF000000)return false;
    v[6]=v[12]=0xF480F400;v[8]=v[14]=2064;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || p.driver_offset!=0xFFF8000 ||
       p.driver_rule!=POLARIS_DRIVER_ACCESS_APERTURE_TAIL || p.candidate_bytes!=0xEFF8000)return false;
    for(u32 bad=0;bad<63;++bad){
        fixture(&b,&bar,v,rom);
        if(bad<24)v[bad]=~0U;
        else if(bad<48)v[bad-24]^=1;
        else if(bad==48)v[11]=v[17]=0x40000000;
        else if(bad==49)v[11]=v[17]=0;
        else if(bad==50)v[1]=v[19]=0x10001;
        else if(bad==51)rom[0]=POLARIS_ROM_MEMORY_ABSENT;
        else if(bad==52)rom[1]|=1ULL<<30;
        else if(bad==53)rom[1]|=2ULL<<30;
        else if(bad==54)rom[4]++;
        else if(bad==55)firmware(rom,0x800000,1);
        else if(bad==56)bar.size=0;
        else if(bad==57)v[0]=v[18]=0x80410310;
        else if(bad==58)v[8]=v[14]=4096;
        else if(bad==59)rom[0]^=1ULL<<16;
        else if(bad==60)firmware(rom,1,1); /* Driver subtraction underflow. */
        else if(bad==61){bar.size=0x300000;driver(rom,65535);}
        else {firmware(rom,31,1);driver(rom,32);}
        k_memset(&p,0xA5,sizeof(p));
        if(polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p))return false;
        for(usize i=0;i<sizeof(p);++i)if(((u8*)&p)[i])return false;
    }
    fixture(&b,&bar,v,rom);
    if(polaris_reservation_decode(0,&bar,v,rom,0x1D000,&p) ||
       polaris_reservation_decode(&b,0,v,rom,0x1D000,&p) ||
       polaris_reservation_decode(&b,&bar,0,rom,0x1D000,&p) ||
       polaris_reservation_decode(&b,&bar,v,0,0x1D000,&p) ||
       polaris_reservation_decode(&b,&bar,v,rom,0,&p) ||
       polaris_reservation_decode(&b,&bar,v,rom,0x1D000,0))return false;
    if(!polaris_reservation_decode(&b,&bar,v,rom,0x1D000,&p) || !page_oracle())return false;
    /* Only synthetic metadata is admitted here. No provider consumes p on real
     * hardware; nonzero ownership/lifetime/scratch blockers stay mandatory. */
    static ScanoutMemoryArena synthetic;k_memset(&synthetic,0,sizeof(synthetic));
    u64 id=0;ScanoutMemoryView view;
    if(!scanout_memory_init(&synthetic,p.candidate_bytes,SCANOUT_MEMORY_OWNED,0,0) ||
       !scanout_memory_allocate(&synthetic,0x300000,4096,&id) ||
       !scanout_memory_lookup(&synthetic,id,&view) ||
       p.candidate_offset+view.offset<p.low_reserved_bytes ||
       p.candidate_offset+view.offset+view.bytes>p.memory.aperture_bytes ||
       p.blockers!=7 || !scanout_memory_free(&synthetic,id) || !scanout_memory_destroy(&synthetic))return false;
    return true;
}
