#include "polaris_memory_map.h"
#include "amd_polaris_registers.h"
#include "lib.h"

bool polaris_memory_map_decode(const BootInfo *boot,const BootDisplayBar *bar,
    const u32 *s,PolarisMemoryMap *out) {
    if(!out)return false;
    k_memset(out,0,sizeof(*out));
    if(!boot || !bar || !s)return false;
    for(u32 i=0;i<POLARIS_MEMORY_FIELDS;++i)
        if(s[i]==~0U || s[i]!=s[i+POLARIS_MEMORY_FIELDS])return false;
    /* Unlike Linux's board workaround, do not silently mask suspect size bits.
     * A stable reported size still does not establish ownership or free VRAM. */
    if(!s[POLARIS_MEMORY_SIZE] || (s[POLARIS_MEMORY_SIZE]&0xFFFF0000U))return false;
    const u64 limit=1ULL<<40;
    u64 bytes=(u64)s[POLARIS_MEMORY_SIZE]<<20;
    u64 start=(u64)(s[POLARIS_MEMORY_MC_FB]&POLARIS_MC_FB_BASE_MASK)<<24;
    u64 end=((u64)(s[POLARIS_MEMORY_MC_FB]>>16)+1ULL)<<24;
    u64 hdp=(u64)s[POLARIS_MEMORY_HDP]<<8;
    if(start>=end || end>limit || bytes!=end-start || hdp!=start ||
        bar->flags!=(BOOT_DISPLAY_BAR_VALID|BOOT_DISPLAY_BAR_MEMORY|
            BOOT_DISPLAY_BAR_64BIT|BOOT_DISPLAY_BAR_PREFETCH) || bar->reserved ||
        !bar->base || (bar->base&0xFFFULL) || !bar->size || (bar->size&0xFFFULL) ||
        bar->base>=limit || bar->size>limit-bar->base || bar->size>bytes ||
        boot->framebuffer_base<bar->base || !boot->framebuffer_size ||
        (boot->framebuffer_base&0xFFFULL) || (boot->framebuffer_size&0xFFFULL))return false;
    u64 offset=boot->framebuffer_base-bar->base;
    if(offset>bar->size || boot->framebuffer_size>bar->size-offset)return false;
    out->installed_bytes=bytes;out->gpu_start=start;out->gpu_end=end;out->hdp_start=hdp;
    out->aperture_cpu=bar->base;out->aperture_bytes=bar->size;
    out->gop_offset=offset;out->gop_bytes=boot->framebuffer_size;
    out->raw_fb_offset=s[POLARIS_MEMORY_FB_OFFSET];return true;
}
