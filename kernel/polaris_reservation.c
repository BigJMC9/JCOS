#include "polaris_reservation.h"
#include "polaris_profile.h"
#include "lib.h"
static u64 max(u64 a,u64 b){return a>b?a:b;}
static u64 align_up(u64 n,u64 alignment){return (n+alignment-1)&~(alignment-1);}
/* Three independently bounded declarations, rounded outward to CPU pages.
 * Normalization preserves every excluded byte, including adjacent ranges. */
static void exclude(PolarisReservationPlan *p,u64 start,u64 bytes){
    if(!bytes)return;
    u64 end=align_up(start+bytes,4096);start&=~4095ULL;
    u32 at=p->exclusion_count++;
    while(at && p->exclusions[at-1].offset>start){
        p->exclusions[at]=p->exclusions[at-1];--at;
    }
    p->exclusions[at]=(PolarisReservationRange){start,end-start};
}
static void candidate(PolarisReservationPlan *p,u64 start,u64 end){
    start=align_up(start,POLARIS_CANDIDATE_ALIGNMENT);
    if(start<end && end-start>p->candidate_bytes){
        p->candidate_offset=start;p->candidate_bytes=end-start;
    }
}
static void plan_gaps(PolarisReservationPlan *p){
    u32 used=0;
    for(u32 i=0;i<p->exclusion_count;++i){
        PolarisReservationRange next=p->exclusions[i];
        if(used && next.offset<=p->exclusions[used-1].offset+p->exclusions[used-1].bytes){
            u64 end=next.offset+next.bytes;
            PolarisReservationRange *last=&p->exclusions[used-1];
            if(end>last->offset+last->bytes)last->bytes=end-last->offset;
        }else p->exclusions[used++]=next;
    }
    for(u32 i=used;i<POLARIS_RESERVATION_EXCLUSIONS;++i)
        p->exclusions[i]=(PolarisReservationRange){0,0};
    p->exclusion_count=used;
    u64 start=0,end=p->memory.aperture_bytes;
    for(u32 i=0;i<used && start<end;++i){
        const PolarisReservationRange *x=&p->exclusions[i];
        if(x->offset>=end)break;
        candidate(p,start,x->offset);
        start=max(start,x->offset+x->bytes);
    }
    candidate(p,start,end);
}
bool polaris_reservation_prefix_admitted(const u32 *v){
    if(!v)return false;
    for(u32 i=0;i<6;++i)
        if(v[i]==~0U || (i ? (v[i]&0x10001U)!=0:
            v[i]!=polaris_profile_qualified()->pipeline.crtc_control))return false;
    return true;
}
bool polaris_reservation_decode(const BootInfo *boot,const BootDisplayBar *bar,
    const u32 *v,const u64 *rom,u32 rom_bytes,PolarisReservationPlan *out){
    if(!out)return false;k_memset(out,0,sizeof(*out));
    if(!boot || !bar || !v || !rom || !polaris_rom_memory_report_valid(rom,rom_bytes) ||
        (rom[0]&65535U) || ((u32)rom[1]>>30))return false;
    for(u32 i=0;i<POLARIS_RESERVATION_LOADS;++i)if(v[i]==~0U)return false;
    if(!polaris_reservation_prefix_admitted(v))return false;
    for(u32 i=0;i<6;++i){
        if(v[i]!=v[18+i])return false;
    }
    for(u32 i=0;i<6;++i)if(v[6+i]!=v[12+i])return false;
    /* Reserved viewport bits are not dimensions. Do not silently mask them. */
    u32 viewport=v[11],width=viewport>>16,height=viewport&65535U;
    if((viewport&0xC000C000U) || (!(v[10]&1U) && (!width || !height)))return false;
    u32 memory[POLARIS_MEMORY_SAMPLES];
    for(u32 i=0;i<4;++i){memory[i]=v[6+i];memory[4+i]=v[12+i];}
    PolarisReservationPlan p;k_memset(&p,0,sizeof(p));
    if(!polaris_memory_map_decode(boot,bar,memory,&p.memory))return false;
    p.pre_os_bytes=(v[10]&1U)?POLARIS_VGA_RESERVE_BYTES:(u64)width*height*4ULL;
    if(p.pre_os_bytes>p.memory.installed_bytes || rom[2]>p.memory.installed_bytes ||
        rom[3]>p.memory.installed_bytes-rom[2])return false;
    p.vga_control=v[10];p.viewport=viewport;
    /* The 9 MiB minimum is conservative even with VGA emulation disabled.
     * Reserve at least the whole GOP extent and observed pre-OS viewport too. */
    p.low_reserved_bytes=align_up(max(POLARIS_VGA_RESERVE_BYTES,
        max(p.pre_os_bytes,p.memory.gop_offset+p.memory.gop_bytes)),4096);
    p.firmware_offset=rom[2];p.firmware_bytes=rom[3];p.driver_request_bytes=rom[4];
    if(p.driver_request_bytes){
        /* ATOM1.5 Note3 specifies the driver's FB access area, not the CPU
         * scratch allocation used by an ATOM interpreter. The descriptor is
         * retained firmware data, so this rule remains an exclusion policy,
         * never evidence of live placement or ownership. */
        u64 end;
        if(p.firmware_offset){
            end=p.firmware_offset;p.driver_rule=POLARIS_DRIVER_ACCESS_BEFORE_FIRMWARE;
        }else if(p.memory.installed_bytes<=0x80000000ULL){
            end=p.memory.installed_bytes;p.driver_rule=POLARIS_DRIVER_ACCESS_VRAM_TAIL;
        }else{
            end=p.memory.aperture_bytes;p.driver_rule=POLARIS_DRIVER_ACCESS_APERTURE_TAIL;
        }
        if(p.driver_request_bytes>end)return false;
        p.driver_offset=end-p.driver_request_bytes;
    }
    p.blockers=POLARIS_RESERVE_NO_OWNERSHIP|POLARIS_RESERVE_NO_DEVICE_COMPLETION|
        (p.driver_request_bytes?POLARIS_RESERVE_SCRATCH_UNPLACED:0U);
    exclude(&p,0,p.low_reserved_bytes);
    exclude(&p,p.firmware_offset,p.firmware_bytes);
    exclude(&p,p.driver_offset,p.driver_request_bytes);
    plan_gaps(&p);
    k_memcpy(out,&p,sizeof(p));return true;
}
