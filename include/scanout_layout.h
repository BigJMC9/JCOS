#ifndef JCOS_SCANOUT_LAYOUT_H
#define JCOS_SCANOUT_LAYOUT_H
#include "user_abi.h"
/* CPU rendering/storage description only. Not a GPU mode, allocation or grant.
 * Formats match the two standard 32-bit GOP byte orders: 0=RGBX,1=BGRX.
 * Caps bound software work and storage; they are not ASIC capability claims. */
#define JCOS_SCANOUT_MAX_DIMENSION 16384U
#define JCOS_SCANOUT_MAX_STRIDE 65536U
#define JCOS_SCANOUT_MAX_BYTES (256ULL*1024ULL*1024ULL)
typedef struct {
    JcosU32 width,height,stride_pixels,pixel_format;
    JcosU64 backing_bytes,required_bytes;
} JcosScanoutLayout;
static inline int jcos_scanout_layout_decode(JcosU64 geometry,JcosU64 pitch_format,
    JcosU64 bytes,JcosScanoutLayout *out) {
    if(!out)return 0;
    out->width=out->height=out->stride_pixels=out->pixel_format=0;
    out->backing_bytes=out->required_bytes=0;
    JcosU32 w=(JcosU32)geometry,h=(JcosU32)(geometry>>32);
    JcosU32 stride=(JcosU32)pitch_format,format=(JcosU32)(pitch_format>>32);
    if(!w || !h || w>JCOS_SCANOUT_MAX_DIMENSION || h>JCOS_SCANOUT_MAX_DIMENSION ||
       stride<w || stride>JCOS_SCANOUT_MAX_STRIDE || format>1U ||
       !bytes || bytes>JCOS_SCANOUT_MAX_BYTES)return 0;
    /* Widen before multiplication. Full rows,including pitch padding,must fit. */
    JcosU64 needed=(JcosU64)stride*(JcosU64)h*4ULL;
    if(needed>bytes)return 0;
    out->width=w;out->height=h;out->stride_pixels=stride;out->pixel_format=format;
    out->backing_bytes=bytes;out->required_bytes=needed;return 1;
}
static inline int jcos_scanout_layout_valid(const JcosScanoutLayout *l) {
    JcosScanoutLayout checked;
    return l && jcos_scanout_layout_decode((JcosU64)l->width|((JcosU64)l->height<<32),
        (JcosU64)l->stride_pixels|((JcosU64)l->pixel_format<<32),l->backing_bytes,&checked) &&
        l->required_bytes==checked.required_bytes;
}
static inline JcosU32 jcos_scanout_pixel(const JcosScanoutLayout *l,JcosU32 rgb) {
    return l->pixel_format ? rgb&0xFFFFFFU :
        ((rgb&0xFF0000U)>>16)|(rgb&0xFF00U)|((rgb&0xFFU)<<16);
}
#endif
