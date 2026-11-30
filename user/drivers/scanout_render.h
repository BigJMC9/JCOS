#ifndef JCOS_SCANOUT_RENDER_H
#define JCOS_SCANOUT_RENDER_H
#include "../../include/scanout_layout.h"
/* Writes visible pixels only;row padding and unused backing remain untouched.
 * Caller must hold the exclusive CPU writer lease for the complete backing. */
int jcos_scanout_diagnostic(volatile JcosU32 *pixels,const JcosScanoutLayout *layout,
    JcosU32 role,int vertical,int dp);
#endif
