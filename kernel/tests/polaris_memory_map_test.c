#include "polaris_memory_map_test.h"
#include "polaris_memory_map.h"
#include "lib.h"

bool polaris_memory_map_test(void){
    BootInfo boot;k_memset(&boot,0,sizeof(boot));
    boot.framebuffer_base=0x50000000ULL;boot.framebuffer_size=0x300000ULL;
    BootDisplayBar bar={.base=0x50000000ULL,.size=0x10000000ULL,.flags=15};
    const u32 golden[8]={0xF4FFF400U,0xF4000000U,4096,0x3D000U,
                        0xF4FFF400U,0xF4000000U,4096,0x3D000U};
    PolarisMemoryMap result;u32 s[8];
    if(!polaris_memory_map_decode(&boot,&bar,golden,&result) ||
       result.installed_bytes!=0x100000000ULL || result.gpu_start!=0xF400000000ULL ||
       result.gpu_end!=0xF500000000ULL || result.hdp_start!=result.gpu_start ||
       result.aperture_cpu!=bar.base || result.aperture_bytes!=bar.size ||
       result.gop_offset || result.gop_bytes!=boot.framebuffer_size ||
       result.raw_fb_offset!=0x3D000U || result.reserved)return false;
    /* Synthetic alternate ranges exercise arithmetic, not physical admission. */
    boot.framebuffer_base+=0x200000ULL;
    if(!polaris_memory_map_decode(&boot,&bar,golden,&result) || result.gop_offset!=0x200000ULL)return false;
    boot.framebuffer_base-=0x200000ULL;
    for(u32 bad=0;bad<32;++bad){
        k_memcpy(s,golden,sizeof(s));
        if(bad<8)s[bad]^=1;
        else if(bad<16)s[bad-8]=~0U;
        else if(bad==16)s[2]=s[6]=0;
        else if(bad==17)s[2]=s[6]=0x10001000U;
        else if(bad==18)s[2]=s[6]=2048;
        else if(bad==19)s[0]=s[4]=0xF400F4FFU;
        else if(bad==20)s[1]=s[5]=0xF4000001U;
        else if(bad==21)bar.flags=3;
        else if(bad==22)bar.reserved=1;
        else if(bad==23)bar.base=~0ULL-0xFFFULL;
        else if(bad==24)bar.size=0x200000000ULL;
        else if(bad==25)bar.size=0;
        else if(bad==26)bar.size++;
        else if(bad==27)boot.framebuffer_base=bar.base-0x1000ULL;
        else if(bad==28)boot.framebuffer_size=bar.size+0x1000ULL;
        else if(bad==29)boot.framebuffer_size=0;
        else if(bad==30)boot.framebuffer_base++;
        else boot.framebuffer_size++;
        k_memset(&result,0xA5,sizeof(result));
        if(polaris_memory_map_decode(&boot,&bar,s,&result))return false;
        for(usize i=0;i<sizeof(result);++i)if(((u8*)&result)[i])return false;
        boot.framebuffer_base=0x50000000ULL;boot.framebuffer_size=0x300000ULL;
        bar.base=0x50000000ULL;bar.size=0x10000000ULL;bar.flags=15;bar.reserved=0;
    }
    /* Highest legal exclusive end and full extent equal to the visible BAR. */
    k_memcpy(s,golden,sizeof(s));s[0]=s[4]=0xFFFFFF00U;s[1]=s[5]=0xFF000000U;
    bar.size=0x100000000ULL;boot.framebuffer_size=bar.size;
    if(!polaris_memory_map_decode(&boot,&bar,s,&result) || result.gpu_end!=(1ULL<<40))return false;
    boot.framebuffer_base+=0x1000ULL;
    if(polaris_memory_map_decode(&boot,&bar,s,&result))return false;
    return !polaris_memory_map_decode(0,&bar,golden,&result) &&
        !polaris_memory_map_decode(&boot,0,golden,&result) &&
        !polaris_memory_map_decode(&boot,&bar,0,&result) &&
        !polaris_memory_map_decode(&boot,&bar,golden,0);
}
