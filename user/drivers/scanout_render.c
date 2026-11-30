#include "scanout_render.h"
#include "../../kernel/font8x8.h"
static void text(volatile JcosU32 *fb,const JcosScanoutLayout *l,JcosU32 y,
    const char *s,JcosU32 rgb) {
    JcosU32 color=jcos_scanout_pixel(l,rgb);
    for(JcosU32 n=0;s[n] && n<100U;++n) {
        JcosU32 x=32U+n*8U,c=(unsigned char)s[n];if(c>=128U)c='?';
        if(x>=l->width || y>=l->height)break;
        for(JcosU32 row=0;row<8U && row<l->height-y;++row)
            for(JcosU32 bit=0;bit<8U && bit<l->width-x;++bit)
                if(font8x8[c][row]&(1U<<(7U-bit)))
                    fb[(JcosU64)(y+row)*l->stride_pixels+x+bit]=color;
    }
}
int jcos_scanout_diagnostic(volatile JcosU32 *fb,const JcosScanoutLayout *l,
    JcosU32 role,int vertical,int dp) {
    if(!fb || ((JcosU64)fb&3ULL) || !jcos_scanout_layout_valid(l) ||
       (role!=1U && role!=2U) || (vertical && dp) ||
       (JcosU64)fb>~0ULL-l->backing_bytes)return 0;
    JcosU32 bg=jcos_scanout_pixel(l,role==2U?0x00182030U:0x00103018U);
    for(JcosU32 y=0;y<l->height;++y)for(JcosU32 x=0;x<l->width;++x)
        fb[(JcosU64)y*l->stride_pixels+x]=bg;
    text(fb,l,40,role==2U?"JA OS - FRESH RING3 RESCUE DISPLAY":
        "JA OS - RING3 POLARIS SAME-BUFFER REBIND",0x00FFFFFFU);
    text(fb,l,64,"DIAGNOSTIC OUTPUT - SERIAL CONTROL REMAINS ACTIVE",0x0000FFFFU);
    text(fb,l,88,dp?"DP BLANK/UNBLANK VERIFIED - INHERITED MODE":vertical?(role==2U?
        "ZERO VERTICAL OVERRIDE RESTORED - BASE TOTAL 1125":
        "VERTICAL OVERRIDE READBACK VERIFIED - TARGET 1133"):
        "INHERITED DISPLAYPORT TIMING - NO GPU RESET",0x00FFFFFFU);
    return 1;
}
