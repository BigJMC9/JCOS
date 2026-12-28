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
typedef struct {
 ScanoutMemoryBacking backing;
 u64 allocation,pages;
 bool metadata_released;
} OwnedRam;
static OwnedRam owned[2];
bool polaris_target_runtime_cleanup(void){
 bool a=polaris_driver_stop(&primary),b=polaris_driver_stop(&rescue);
 if(!a || !b)return false;
 if(allocation){if(!frame_free_range(phys_to_frame(allocation),pages))return false;allocation=pages=0;}
 for(u32 n=0;n<2;++n)if(owned[n].allocation){
  if(!owned[n].metadata_released){
   if(!scanout_memory_backing_release(&owned[n].backing))return false;
   owned[n].metadata_released=true;
  }
  if(!frame_free_range(phys_to_frame(owned[n].allocation),owned[n].pages))return false;
  k_memset(&owned[n],0,sizeof(owned[n]));
 }
 return true;
}
typedef struct {u64 gpu,live;u32 writes,frame;} RamTarget;
static bool admitted(void *p){(void)p;return true;}
static bool wait(void *p){(void)p;return true;}
static bool write(void *p,PolarisDisplayRegister field,u32 value){
 RamTarget *t=p;
 if(t->writes>=2 || field!=(t->writes?POLARIS_REG_PRIMARY_LOW:POLARIS_REG_PRIMARY_HIGH) ||
  value!=(t->writes?(u32)t->gpu:(u32)(t->gpu>>32)))return false;
 t->live=t->writes?(t->live&0xFFFFFFFF00000000ULL)|value:((u64)value<<32)|(u32)t->live;
 ++t->writes;return true;
}
static bool read(void *p,PolarisRebindRead field,u32 *out){
 RamTarget *t=p;
 switch(field){
 case POLARIS_REBIND_LOW:*out=(u32)t->live;break;
 case POLARIS_REBIND_HIGH:*out=(u32)(t->live>>32);break;
 case POLARIS_REBIND_CRTC:*out=0x80410311;break;
 case POLARIS_REBIND_UPDATE:*out=0;break;
 case POLARIS_REBIND_FLIP:*out=0x20;break;
 case POLARIS_REBIND_FRAME:t->frame+=3;*out=t->frame;break;
 default:return false;
 }return true;
}
static bool execute_round(PolarisDriver *d,u64 id,RamTarget *target,bool switching,u64 current){
 PolarisPlaneWitness w;k_memset(&w,0,sizeof(w));
 w.values[0][1]=w.values[1][1]=0x20;w.values[0][2]=100;w.values[1][2]=110;
 PolarisProgramPlan plan;
 PolarisProgramIo io={target,admitted,write,read,wait};PolarisProgramResult result;
 return polaris_driver_plan(d,id,&w,&plan) && plan.gpu_address==target->gpu &&
  (switching?polaris_driver_program_switch(d,&plan,current,&io,&result):polaris_driver_program(d,&plan,&io,&result)) && result.complete &&
  result.reads==14 && result.write_attempts==2 && result.polls==1 && result.frame_delta==3 && target->writes==2 && target->live==target->gpu;
}
static bool execute(PolarisDriver *d,u64 id,u64 gpu){
 RamTarget target={gpu,gpu,0,0};return execute_round(d,id,&target,false,0);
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
static bool pixels(const JcosScanoutLayout *l,u32 role,u64 base){
 const u32 *p=phys_to_virt(base+VM_PAGE_SIZE);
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
 const u32 *before=phys_to_virt(base),*after=phys_to_virt(base+VM_PAGE_SIZE+l->backing_bytes);
 for(u32 n=0;n<VM_PAGE_SIZE/4;++n)if(before[n]!=0xA5A5A5A5 || after[n]!=0xA5A5A5A5)return false;
 return true;
}
static bool pins(ScanoutMemoryBacking *b,u32 cpu,u32 device){
 ScanoutMemoryView v;
 return scanout_memory_lookup(&b->arena,b->block,&v) && v.origin==SCANOUT_MEMORY_OWNED &&
  v.cpu_pins==cpu && v.device_pins==device;
}
static bool untouched(const OwnedRam *m){
 const u8 *p=phys_to_virt(m->allocation);
 for(u64 n=0;n<m->pages*VM_PAGE_SIZE;++n)if(p[n]!=0xA5)return false;
 return true;
}
static bool independent_owned_targets(void){
 const u32 layouts[][4]={{640,480,672,0},{800,600,832,1},{1024,768,1024,1},{48,44,64,0}};
 const u64 gpu[]={0x1234567800ULL,0xF401000000ULL,0x1FFFFF0000ULL,0xABCDEF0000ULL};
 for(u32 n=0;n<ARRAY_COUNT(layouts);++n){
  u64 required=(u64)layouts[n][2]*layouts[n][1]*4;
  u64 bytes=((required+4095ULL)&~4095ULL)+VM_PAGE_SIZE;
  PolarisSurfaceRuntime target[2];ProgramBorrowedMappingSpec m[2];
  k_memset(m,0,sizeof(m));
  for(u32 i=0;i<2;++i){
   OwnedRam *o=&owned[i];o->pages=bytes/VM_PAGE_SIZE+2;
   o->allocation=pmm_alloc_pages(o->pages);if(!o->allocation)return false;
   k_memset(phys_to_virt(o->allocation),0xA5,o->pages*VM_PAGE_SIZE);
   if(!scanout_memory_backing_init_owned(&o->backing,o->allocation+VM_PAGE_SIZE,bytes,false) ||
    !polaris_surface_target_init(polaris_profile_qualified(),o->backing.physical_base,gpu[n]+(u64)i*0x10000000ULL,
     (u64)layouts[n][0]|((u64)layouts[n][1]<<32),(u64)layouts[n][2]|((u64)layouts[n][3]<<32),bytes,&target[i]))return false;
   m[i].physical_base=target[i].cpu_base;m[i].size=bytes;m[i].virtual_base=POLARIS_NATIVE_FB_VA;m[i].backing=&o->backing;
  }
  if(owned[0].allocation==owned[1].allocation || owned[0].backing.arena.id==owned[1].backing.arena.id ||
   !polaris_driver_reserve_target(&primary,1,&target[0],&m[0]) ||
   !polaris_driver_reserve_target(&rescue,2,&target[1],&m[1]) ||
   !pins(&owned[0].backing,1,0) || !pins(&owned[1].backing,1,0) ||
   !mapping(&primary,m[0].physical_base,bytes/VM_PAGE_SIZE,VM_USER) ||
   !mapping(&rescue,m[1].physical_base,bytes/VM_PAGE_SIZE,VM_USER) ||
   scanout_memory_backing_release(&owned[0].backing) || scanout_memory_backing_release(&owned[1].backing))return false;
  RamTarget model={target[0].gpu_address,0xF400000000ULL,0,0};
  /* A fresh actual process must refuse a wrong current address before either
   * modeled store. Its owned alias stays RO and both backings remain pinned. */
  if(!n){
   if(execute_round(&primary,590,&model,true,model.live+256) || model.writes ||
    model.live!=0xF400000000ULL || !primary.program_attempted ||
    !pins(&owned[0].backing,1,0) || !pins(&owned[1].backing,1,0) ||
    !mapping(&primary,m[0].physical_base,bytes/VM_PAGE_SIZE,VM_USER) ||
    !untouched(&owned[0]) || !untouched(&owned[1]) || !polaris_driver_stop(&primary) ||
    !polaris_driver_reserve_target(&primary,1,&target[0],&m[0]))return false;
   model.writes=model.frame=0;
  }
  ScanoutMemoryCpuLease stale;
  k_memcpy(&stale,&primary.service.program.borrowed_lease,sizeof(stale));stale.self=&stale;
  u64 device[2],pid=primary.process_id,rid=rescue.process_id;
  /* Counter-model device references only. No GPU ever accesses this PMM RAM.
   * A real provider must supply its own device-completion proof before unpin. */
  if(!scanout_memory_pin(&owned[0].backing.arena,owned[0].backing.block,SCANOUT_MEMORY_DEVICE_PIN,700+n,&device[0]) ||
   !execute_round(&primary,600+n*2,&model,true,0xF400000000ULL) ||
   !program_borrowed_set_writable(&primary.service.program,pid,true) || !polaris_driver_draw(&primary) ||
   !pixels(&target[0].layout,1,owned[0].allocation) || !untouched(&owned[1]) ||
   !polaris_driver_diagnostic(&primary,false))return false;
  /* Break only the test's exact-unmap witness. The actual PTE stays installed;
   * failed teardown must retain its owned backing and CPU pin. */
  frame_t expected=primary.service.program.borrowed_first_frame;
  primary.service.program.borrowed_first_frame=expected+1;
  bool held=!polaris_driver_stop(&primary) && program_instance_needs_cleanup(&primary.service.program);
  primary.service.program.borrowed_first_frame=expected;
  frame_t actual;
  if(!held || !pins(&owned[0].backing,1,1) || scanout_memory_backing_release(&owned[0].backing) ||
   !address_space_query_page(process_address_space(&primary.service.program.process),m[0].virtual_base,&actual,0) ||
   actual!=expected || !untouched(&owned[1]) || !polaris_driver_stop(&primary) ||
   !pins(&owned[0].backing,0,1) || scanout_memory_backing_release(&owned[0].backing) ||
   !mapping(&rescue,m[1].physical_base,bytes/VM_PAGE_SIZE,VM_USER))return false;
  /* Keep the old reference while pinning the destination before its first
   * store. The shared modeled address now names the primary allocation. */
  model.gpu=target[1].gpu_address;model.writes=model.frame=0;
  if(!scanout_memory_pin(&owned[1].backing.arena,owned[1].backing.block,SCANOUT_MEMORY_DEVICE_PIN,800+n,&device[1]) ||
   !execute_round(&rescue,601+n*2,&model,true,target[0].gpu_address) ||
   !program_borrowed_set_writable(&rescue.service.program,rid,true) || !polaris_driver_draw(&rescue) ||
   !pixels(&target[1].layout,2,owned[1].allocation) || !pixels(&target[0].layout,1,owned[0].allocation) ||
   !polaris_driver_stop(&rescue) || !pins(&owned[1].backing,0,1) || !pins(&owned[0].backing,0,1) ||
   scanout_memory_backing_release(&owned[1].backing) || scanout_memory_backing_release(&owned[0].backing))return false;
  for(u32 i=0;i<2;++i)if(!scanout_memory_unpin(&owned[i].backing.arena,owned[i].backing.block,
   device[i],SCANOUT_MEMORY_DEVICE_PIN,(i?800:700)+n))return false;
  /* Reuse the same metadata and physical span only after all modeled device
   * and verified CPU references ended; the old generation must stay invalid. */
  u64 old_id=owned[0].backing.arena.id,old_block=owned[0].backing.block;
  ScanoutMemoryCpuLease fresh;k_memset(&fresh,0,sizeof(fresh));
  if(!scanout_memory_backing_release(&owned[0].backing) || scanout_memory_cpu_valid(&stale,pid) ||
   !scanout_memory_backing_init_owned(&owned[0].backing,m[0].physical_base,bytes,false) ||
   old_id==owned[0].backing.arena.id || old_block==owned[0].backing.block ||
   !scanout_memory_cpu_acquire(&owned[0].backing,m[0].physical_base,bytes,false,pid,&fresh) ||
   scanout_memory_cpu_release(&stale,pid) || !scanout_memory_cpu_valid(&fresh,pid) ||
   !scanout_memory_cpu_release(&fresh,pid) || !polaris_target_runtime_cleanup())return false;
 }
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
   !polaris_driver_draw(&primary) || !pixels(&layout,1,allocation) || !polaris_driver_diagnostic(&primary,false) ||
   !polaris_driver_stop(&primary) || program_instance_needs_cleanup(&primary.service.program) ||
   !mapping(&rescue,m.physical_base,bytes/VM_PAGE_SIZE,VM_USER) || !pixels(&layout,1,allocation))goto fail;
  if(!execute(&rescue,401+n*2,gpu[n]))goto fail;
  before=pmm_stats().free_pages;
  if(!program_borrowed_set_writable(&rescue.service.program,rid,true) || before!=pmm_stats().free_pages ||
   !polaris_driver_draw(&rescue) || !pixels(&layout,2,allocation) || !polaris_target_runtime_cleanup())goto fail;
 }
 if(!independent_owned_targets())goto fail;
 if(free!=pmm_stats().free_pages || processes!=process_object_count() || spaces!=address_space_object_count() ||
  objects!=device_resource_object_count() || endpoints!=endpoint_object_count())goto fail;
 terminal_writeln("  ACTUAL RING3 VARIABLE TARGETS / FOUR LAYOUTS / TWO FORMATS / FOUR GPU ADDRESSES (RAM ONLY): PASS");
 terminal_writeln("  PRIMARY FAULT / FRESH RESCUE / EVERY PIXEL / PADDING AND GUARDS / FULL CPU BASELINE: PASS");
 terminal_writeln("  DESCRIBED TARGETS DO NOT QUALIFY PHYSICAL STORAGE, MODES OR GPU IO.");
 terminal_writeln("  ACTUAL RING3 INDEPENDENT OWNED RAM / PRIMARY AND RESCUE / FOUR LAYOUTS: PASS");
 terminal_writeln("  FAILED UNMAP RETAINS OWNED BACKING / DEVICE PIN BLOCKS RELEASE / STALE GENERATIONS: PASS");
 terminal_writeln("  OWNED RAM RELEASE FOLLOWS VERIFIED CPU TEARDOWN AND MODELED DEVICE RETIREMENT; NO VRAM PROVIDER.");
 terminal_writeln("  ACTUAL RING3 CURRENT-TO-PRIMARY-TO-RESCUE ADDRESS SWITCH / FOUR OWNED RAM PAIRS: PASS");
 terminal_writeln("  WRONG CURRENT ADDRESS REFUSED BEFORE STORES / BOTH BACKINGS RETAINED / OLD DEVICE PIN NOT RETIRED BY SWITCH: PASS");
 return true;
fail:
 (void)polaris_target_runtime_cleanup();
 terminal_writeln("  ACTUAL RING3 VARIABLE TARGET / GUARDED RAM CLEANUP: FAILED");return false;
}
