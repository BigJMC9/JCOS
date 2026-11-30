#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../user/drivers/scanout_render.h"
#include "../../kernel/font8x8.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"scanout layout line%d: %s\n",__LINE__,#x);exit(1);}}while(0)
static int zero(const void *p,size_t n){const unsigned char *q=p;for(size_t i=0;i<n;++i)if(q[i])return 0;return 1;}
static JcosU32 pixel(unsigned format,JcosU32 rgb){return format?rgb:((rgb&255U)<<16)|(rgb&0xFF00U)|((rgb>>16)&255U);}
static void expected_text(JcosU32 *p,unsigned w,unsigned h,unsigned stride,unsigned format,unsigned y,const char *s,unsigned rgb){
 for(unsigned n=0;s[n]&&n<100;++n)for(unsigned dy=0;dy<8;++dy)for(unsigned dx=0;dx<8;++dx){
  unsigned x=32+8*n+dx;if(x<w&&y+dy<h&&((font8x8[(unsigned char)s[n]][dy]>>(7-dx))&1U))p[(size_t)(y+dy)*stride+x]=pixel(format,rgb);
 }
}
int main(void){
 JcosScanoutLayout l;CHECK(jcos_scanout_layout_decode(1024ULL|(768ULL<<32),1024ULL|(1ULL<<32),0x300000,&l));
 CHECK(l.required_bytes==0x300000&&jcos_scanout_layout_valid(&l)&&jcos_scanout_pixel(&l,0x123456)==0x123456);
 JcosU64 geo=1024ULL|(768ULL<<32),pitch=1024ULL|(1ULL<<32);
 for(unsigned n=0;n<12;++n){
  JcosU64 g=geo,p=pitch,b=0x300000;
  switch(n){case 0:g=768ULL<<32;break;case 1:g=1024;break;case 2:g=16385ULL|(768ULL<<32);break;case 3:g=1024ULL|(16385ULL<<32);break;
  case 4:p=1023ULL|(1ULL<<32);break;case 5:p=65537ULL;break;case 6:p=1024ULL|(2ULL<<32);break;case 7:b=0;break;case 8:b=JCOS_SCANOUT_MAX_BYTES+1;break;
  case 9:b=0x2FFFFF;break;case 10:g=~0ULL;break;default:p=~0ULL;break;}
  memset(&l,0xA5,sizeof(l));CHECK(!jcos_scanout_layout_decode(g,p,b,&l)&&zero(&l,sizeof(l)));
 }
 CHECK(!jcos_scanout_layout_decode(geo,pitch,0x300000,0)&&!jcos_scanout_layout_valid(0));
 CHECK(jcos_scanout_layout_decode(1ULL|(1024ULL<<32),65536,JCOS_SCANOUT_MAX_BYTES,&l)&&l.required_bytes==JCOS_SCANOUT_MAX_BYTES);
 const unsigned layouts[][4]={{1,1,1,0},{31,39,40,1},{40,41,48,0},{81,47,96,1},{640,480,672,0},{1280,720,1344,1},{1024,768,1024,1}};
 unsigned cases=0;
 for(unsigned n=0;n<sizeof(layouts)/sizeof(layouts[0]);++n){
  unsigned w=layouts[n][0],h=layouts[n][1],stride=layouts[n][2],f=layouts[n][3];size_t words=(size_t)stride*h+29;
  CHECK(jcos_scanout_layout_decode(w|((JcosU64)h<<32),stride|((JcosU64)f<<32),words*4,&l));
  JcosU32 *actual=malloc((words+32)*4),*expect=malloc((words+32)*4);CHECK(actual&&expect);
  for(unsigned role=1;role<=2;++role)for(unsigned kind=0;kind<3;++kind){
   for(size_t i=0;i<words+32;++i)actual[i]=expect[i]=0x7CB19D43U;
   JcosU32 *e=expect+16;unsigned bg=role==1?0x103018U:0x182030U;
   for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)e[(size_t)y*stride+x]=pixel(f,bg);
   expected_text(e,w,h,stride,f,40,role==1?"JA OS - RING3 POLARIS SAME-BUFFER REBIND":"JA OS - FRESH RING3 RESCUE DISPLAY",0xFFFFFF);
   expected_text(e,w,h,stride,f,64,"DIAGNOSTIC OUTPUT - SERIAL CONTROL REMAINS ACTIVE",0xFFFF);
   expected_text(e,w,h,stride,f,88,kind==2?"DP BLANK/UNBLANK VERIFIED - INHERITED MODE":kind==1?(role==1?
    "VERTICAL OVERRIDE READBACK VERIFIED - TARGET 1133":"ZERO VERTICAL OVERRIDE RESTORED - BASE TOTAL 1125"):
    "INHERITED DISPLAYPORT TIMING - NO GPU RESET",0xFFFFFF);
   CHECK(jcos_scanout_diagnostic(actual+16,&l,role,kind==1,kind==2));CHECK(!memcmp(actual,expect,(words+32)*4));++cases;
  }
  free(actual);free(expect);
 }
 CHECK(cases==42);CHECK(jcos_scanout_layout_decode(geo,pitch,0x300000,&l));
 JcosU32 untouched[64];for(unsigned i=0;i<64;++i)untouched[i]=0x7CB19D43U;
 CHECK(!jcos_scanout_diagnostic(untouched,&l,0,0,0)&&!jcos_scanout_diagnostic(untouched,&l,3,0,0)&&!jcos_scanout_diagnostic(untouched,&l,1,1,1));
 CHECK(!jcos_scanout_diagnostic(0,&l,1,0,0)&&!jcos_scanout_diagnostic((void*)1,&l,1,0,0)&&!jcos_scanout_diagnostic((void*)(~0ULL-3),&l,1,0,0));
 ++l.required_bytes;CHECK(!jcos_scanout_diagnostic(untouched,&l,1,0,0));for(unsigned i=0;i<64;++i)CHECK(untouched[i]==0x7CB19D43U);
 puts("PASS: checked scanout dimensions/stride/formats/storage bounds;42 full golden renderer cases;RGBX/BGRX,clipping,padded pitch,extra backing and guards unchanged;invalid inputs cause zero writes;CPU RAM only.");return 0;
}
