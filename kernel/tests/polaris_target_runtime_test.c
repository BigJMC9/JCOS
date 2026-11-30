#include "polaris_target_runtime_test.h"
#include "polaris_driver.h"
#include "pmm.h"
#include "physmap.h"
#include "address_space.h"
#include "device_resource.h"
#include "endpoint.h"
#include "font8x8.h"
#include "terminal.h"
#include "lib.h"

/* Ordinary PMM RAM only. These effectors model register values/counters and
 * cannot reach PCI, BAR mappings, GPU memory or a device assignment. */
static PolarisDriver primary,rescue;
static u64 allocation,pages;
bool polaris_target_runtime_cleanup(void){
 bool a=polaris_driver_stop(&primary),b=polaris_driver_stop(&rescue);
 if(!a || !b)return false;
 if(allocation){if(!frame_free_range(phys_to_frame(allocation),pages))return false;allocation=pages=0;}
 return true;
}
typedef struct {u64 gpu;u32 writes,frame;} RamTarget;
static bool admitted(void *p){(void)p;return true;}
static bool wait(void *p){(void)p;return true;}
static bool write(void *p,PolarisDisplayRegister field,u32 value){
 RamTarget *t=p;
 if(t->writes>=2 || field!=(t->writes?POLARIS_REG_PRIMARY_LOW:POLARIS_REG_PRIMARY_HIGH) ||
  value!=(t->writes?(u32)t->gpu:(u32)(t->gpu>>32)))return false;
 ++t->writes;return true;
}
static bool read(void *p,PolarisRebindRead field,u32 *out){
 RamTarget *t=p;
 switch(field){
 case POLARIS_REBIND_LOW:*out=(u32)t->gpu;break;
 case POLARIS_REBIND_HIGH:*out=(u32)(t->gpu>>32);break;
 case POLARIS_REBIND_CRTC:*out=0x80410311;break;
 case POLARIS_REBIND_UPDATE:*out=0;break;
 case POLARIS_REBIND_FLIP:*out=0x20;break;
 case POLARIS_REBIND_FRAME:t->frame+=3;*out=t->frame;break;
 default:return false;
 }return true;
}
static bool execute(PolarisDriver *d,u64 id,u64 gpu){
 PolarisPlaneWitness w;k_memset(&w,0,sizeof(w));
 w.values[0][1]=w.values[1][1]=0x20;w.values[0][2]=100;w.values[1][2]=110;
 PolarisProgramPlan plan;RamTarget target={gpu,0,0};
 PolarisProgramIo io={&target,admitted,write,read,wait};PolarisProgramResult result;
 return polaris_driver_plan(d,id,&w,&plan) && plan.gpu_address==gpu &&
  polaris_driver_program(d,&plan,&io,&result) && result.complete &&
  result.reads==14 && result.write_attempts==2 && result.polls==1 && result.frame_delta==3 && target.writes==2;
}
static bool mapping(PolarisDriver *d,u64 cpu,u64 count,vm_flags_t expected){
 for(u64 n=0;n<count;++n){
  frame_t frame;vm_flags_t flags;
  if(!address_space_query_page(process_address_space(&d->service.program.process),
   POLARIS_NATIVE_FB_VA+n*VM_PAGE_SIZE,&frame,&flags) || frame!=phys_to_frame(cpu)+n || flags!=expected)return false;
 }
 frame_t frame;vm_flags_t flags;
 return !address_space_query_page(process_address_space(&d->service.program.process),
  POLARIS_NATIVE_FB_VA+count*VM_PAGE_SIZE,&frame,&flags);
}
static u32 color(u32 rgb,u32 format){
 return format?rgb:((rgb&255U)<<16)|(rgb&0xFF00U)|((rgb>>16)&255U);
}
/* Independent pixel oracle includes every background bit, clipped glyphs,
 * asymmetric colors, stride padding, spare backing and both guard pages. */
static bool pixels(const JcosScanoutLayout *l,u32 role){
 const u32 *p=phys_to_virt(allocation+VM_PAGE_SIZE);
 const char *lines[]={role==1?"JA OS - RING3 POLARIS SAME-BUFFER REBIND":"JA OS - FRESH RING3 RESCUE DISPLAY",
  "DIAGNOSTIC OUTPUT - SERIAL CONTROL REMAINS ACTIVE","INHERITED DISPLAYPORT TIMING - NO GPU RESET"};
 for(u64 n=0;n<l->backing_bytes/4;++n){
  u64 y=n/l->stride_pixels,x=n%l->stride_pixels;u32 expected=0xA5A5A5A5;
  if(y<l->height && x<l->width){
   expected=color(role==1?0x103018:0x182030,l->pixel_format);
   for(u32 line=0;line<3;++line){
    u32 top=40+24*line;
    if(y<top || y>=top+8 || x<32)continue;
    u64 glyph=(x-32)/8;
    if(glyph<k_strlen(lines[line]) && (font8x8[(u8)lines[line][glyph]][y-top]&(1U<<(7U-((x-32)%8)))))
     expected=color(line==1?0xFFFF:0xFFFFFF,l->pixel_format);
   }
  }
  if(p[n]!=expected)return false;
 }
 const u32 *before=phys_to_virt(allocation),*after=phys_to_virt(allocation+VM_PAGE_SIZE+l->backing_bytes);
 for(u32 n=0;n<VM_PAGE_SIZE/4;++n)if(before[n]!=0xA5A5A5A5 || after[n]!=0xA5A5A5A5)return false;
 return true;
}
bool polaris_target_runtime_test(void){
 if(!polaris_target_runtime_cleanup())return false;
 u64 free=pmm_stats().free_pages;
 u32 processes=process_object_count(),spaces=address_space_object_count(),objects=device_resource_object_count(),endpoints=endpoint_object_count();
 const u32 layouts[][4]={{640,480,672,0},{800,600,832,1},{1024,768,1024,1},{48,44,64,0}};
 const u64 gpu[]={0x1234567800ULL,0xF401000000ULL,0x1FFFFF0000ULL,0xABCDEF0000ULL};
 for(u32 n=0;n<ARRAY_COUNT(layouts);++n){
  u64 required=(u64)layouts[n][2]*layouts[n][1]*4;
  u64 bytes=((required+4095ULL)&~4095ULL)+VM_PAGE_SIZE;
  pages=bytes/VM_PAGE_SIZE+2;allocation=pmm_alloc_pages(pages);if(!allocation)goto fail;
  k_memset(phys_to_virt(allocation),0xA5,pages*VM_PAGE_SIZE);
  PolarisSurfaceRuntime target;
  if(!polaris_surface_target_init(polaris_profile_qualified(),allocation+VM_PAGE_SIZE,gpu[n],
   (u64)layouts[n][0]|((u64)layouts[n][1]<<32),(u64)layouts[n][2]|((u64)layouts[n][3]<<32),bytes,&target) ||
   polaris_surface_runtime_valid(&target))goto fail;
  JcosScanoutLayout layout;k_memcpy(&layout,&target.layout,sizeof(layout));
  ProgramBorrowedMappingSpec m={0};m.physical_base=target.cpu_base;m.size=bytes;m.virtual_base=POLARIS_NATIVE_FB_VA;
  if(!polaris_driver_reserve_target(&primary,1,&target,&m) || !polaris_driver_reserve_target(&rescue,2,&target,&m))goto fail;
  u64 pid=primary.process_id,rid=rescue.process_id;
  if(!pid || !rid || pid==rid || primary.connection.incarnation==rescue.connection.incarnation ||
   !mapping(&primary,m.physical_base,bytes/VM_PAGE_SIZE,VM_USER) || !mapping(&rescue,m.physical_base,bytes/VM_PAGE_SIZE,VM_USER))goto fail;
  target.gpu_address=0;target.cpu_base=0;target.layout.width=1; /* Caller storage cannot rewrite either retained target. */
  if(primary.runtime.gpu_address!=gpu[n] || rescue.runtime.gpu_address!=gpu[n] ||
   primary.runtime.layout.width!=layouts[n][0] || rescue.runtime.layout.width!=layouts[n][0] ||
   polaris_driver_attach_retained(&primary,123) || !execute(&primary,400+n*2,gpu[n]))goto fail;
  u64 before=pmm_stats().free_pages;
  if(!program_borrowed_set_writable(&primary.service.program,pid,true) || before!=pmm_stats().free_pages ||
   !polaris_driver_draw(&primary) || !pixels(&layout,1) || !polaris_driver_diagnostic(&primary,false) ||
   !polaris_driver_stop(&primary) || program_instance_needs_cleanup(&primary.service.program) ||
   !mapping(&rescue,m.physical_base,bytes/VM_PAGE_SIZE,VM_USER) || !pixels(&layout,1))goto fail;
  if(!execute(&rescue,401+n*2,gpu[n]))goto fail;
  before=pmm_stats().free_pages;
  if(!program_borrowed_set_writable(&rescue.service.program,rid,true) || before!=pmm_stats().free_pages ||
   !polaris_driver_draw(&rescue) || !pixels(&layout,2) || !polaris_target_runtime_cleanup())goto fail;
 }
 if(free!=pmm_stats().free_pages || processes!=process_object_count() || spaces!=address_space_object_count() ||
  objects!=device_resource_object_count() || endpoints!=endpoint_object_count())goto fail;
 terminal_writeln("  ACTUAL RING3 VARIABLE TARGETS / FOUR LAYOUTS / TWO FORMATS / FOUR GPU ADDRESSES (RAM ONLY): PASS");
 terminal_writeln("  PRIMARY FAULT / FRESH RESCUE / EVERY PIXEL / PADDING AND GUARDS / FULL CPU BASELINE: PASS");
 terminal_writeln("  DESCRIBED TARGETS DO NOT QUALIFY PHYSICAL STORAGE, MODES OR GPU IO.");
 return true;
fail:
 (void)polaris_target_runtime_cleanup();
 terminal_writeln("  ACTUAL RING3 VARIABLE TARGET / GUARDED RAM CLEANUP: FAILED");return false;
}
