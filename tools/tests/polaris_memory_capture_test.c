/* Production diagnostic controller with injected CPU routing/lifetime failures.
 * The actual MMIO binding is tested separately; no device access here. */
#include <stdio.h>
#include "polaris_inventory.h"
#include <stdlib.h>
#include <string.h>
#include "../../kernel/polaris_memory_map.h"
#include "../../kernel/polaris_mmio.h"
#include "../../kernel/polaris_read_profile.h"
#include "../../kernel/framebuffer.h"
#include "../../kernel/display.h"
#include "../../kernel/terminal.h"
#include "../../kernel/polaris_link.h"
#include "../../kernel/polaris_rom.h"
static int fault;
static u32 reads,steps,inventory,bar_queries,creates,stores,unexpected,rom_calls;
static bool joint,pipe_state;
static bool joint_read(u32,u32,u32,u64,u32*);
static bool live,owned,mapped,held,complete,retained,retry,reservation,vm,engine,surfaces,cap_live;
static bool query,no_record,valid_record,chunk_record,usage;
static Process owner={.id=77,.initialized=true,.kernel=true};
static PciDevice selected[2];
void terminal_write(const char *s){
 if(query && pipe_state && strstr(s,"POLARIS_PIPE_STATE_DATA V1"))valid_record=true;
 if(query && strstr(s,joint?"POLARIS_INVENTORY_DATA V1":"POLARIS_SURFACE_DATA V1"))valid_record=true;
 if(query && strstr(s,joint?"POLARIS_INVENTORY_CHUNK V1":"POLARIS_SURFACE_CHUNK V1"))chunk_record=true;
}
void terminal_writeln(const char *s){
 if(query && strstr(s,"NO VALIDATED RETAINED CAPTURE"))no_record=true;
 if(query && strstr(s,"USAGE:"))usage=true;
 if(strstr(s,"SHARED CAPTURE WINDOW ONLY;"))complete=true;
 if(strstr(s,"PIPE STATE OBSERVATION COMPLETE;"))complete=true;
 if(strstr(s,"SURFACE OBSERVATION COMPLETE;"))complete=true;
 if(strstr(s,"ENGINE OBSERVATION COMPLETE;"))complete=true;
 if(strstr(s,"VM OBSERVATION COMPLETE;"))complete=true;
 if(strstr(s,"MEMORY OBSERVATION COMPLETE;"))complete=true;
 if(strstr(s,"RESERVATION PLAN COMPLETE;"))complete=true;
 if(strstr(s,"CLEANUP RETAINED;"))retained=true;
 if(strstr(s,"ONE LINK/TIMING/MEMORY ATTEMPT"))retry=true;
}
void terminal_write_u64(u64 n){(void)n;}
void terminal_write_hex(u64 n){(void)n;}
void terminal_putchar(char c){(void)c;}
void serial_write(const char *s){(void)s;}
void serial_write_u64(u64 n){(void)n;}
void serial_write_hex(u64 n){(void)n;}
bool polaris_read_profile_inspect(const BootInfo *b,PolarisReadReport *r){
 (void)b;memset(r,0,sizeof(*r));r->blockers=fault==2?POLARIS_READ_BLOCK_TARGET:POLARIS_READ_UNQUALIFIED;return fault!=1;
}
bool timer_initialized(void){return fault!=3;}
u32 timer_frequency(void){return fault==4?0:(surfaces||joint)?1000:100;}
u64 timer_ticks(void){return ++steps*(fault==5?2000ULL:1ULL);}
bool scheduler_preemption_enabled(void){return fault!=6;}
bool serial_available(void){return fault!=7;}
bool device_mmio_interrupts_enabled(void){return fault!=8;}
bool framebuffer_firmware_valid(void){return fault!=9;}
bool framebuffer_writers_idle(void){return fault!=10;}
DisplayLeaseState display_direct_state(void){return fault==11?DISPLAY_LEASE_USER:DISPLAY_LEASE_KERNEL;}
u32 pci_device_count(void){return fault==12?2:1;}
const PciDevice *pci_device(u32 n){return n<2?&selected[n]:0;}
bool display_probe_matches_gop(const BootInfo *b,const PciDevice *d){(void)b;return d && fault!=13;}
bool display_probe_read(const PciDevice *d,DisplayProbeInfo *i){(void)d;memset(i,0,sizeof(*i));++inventory;return fault!=14 && !(fault==15 && inventory==2);}
bool display_probe_firmware_bar(const BootInfo *b,const PciDevice *d,const DisplayProbeInfo *i,u32 n,BootDisplayBar *out){
 (void)b;(void)d;(void)i;++bar_queries;if(n || fault==16)return false;
 memset(out,0,sizeof(*out));out->base=0x50000000;out->size=0x10000000;out->flags=15;
 if(fault==17 && bar_queries==2)out->size>>=1;
 return true;
}
Process *process_kernel(void){return &owner;}
CapabilityTable *process_capabilities(Process *p){(void)p;return 0;}
bool capability_revoke(CapabilityTable *t,CapabilityHandle c){(void)t;if(c!=17 || fault==26)return false;cap_live=false;return true;}
bool pci_assignment_create(PciAssignment *a,const PciDevice *d){(void)a;(void)d;++creates;live=fault!=18;return live;}
bool pci_assignment_claim_supervised(PciAssignment *a,CapabilityHandle *c){(void)a;if(fault==19 || fault==27)return false;owned=cap_live=true;*c=17;return true;}
bool pci_assignment_valid(const PciAssignment *a){(void)a;return live;}
u64 pci_assignment_owner_process_id(const PciAssignment *a){(void)a;return owned?77:0;}
PciAssignmentState pci_assignment_state(const PciAssignment *a){(void)a;return owned?PCI_ASSIGNMENT_ASSIGNED:PCI_ASSIGNMENT_AVAILABLE;}
bool pci_assignment_force_quarantine(PciAssignment *a,u64 n){(void)a;return n==77 && fault!=25;}
bool pci_assignment_destroy(PciAssignment *a){(void)a;if(fault==27)return false;live=false;return true;}
bool polaris_mmio_binding_valid(const PolarisMmioBinding *b){(void)b;return mapped;}
u64 polaris_mmio_binding_identity(const PolarisMmioBinding *b){(void)b;return mapped?19:0;}
bool polaris_mmio_prepare_supervised(PolarisMmioBinding *b,const BootInfo *v,PciAssignment *a,CapabilityHandle c){(void)b;(void)v;(void)a;mapped=c==17 && fault!=20;return mapped;}
bool polaris_mmio_prepare_location(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;return id==19 && fault!=21;}
bool polaris_mmio_prepare_memory(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;return id==19 && fault!=22;}
bool polaris_mmio_prepare_reservation(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;if(!reservation){++unexpected;return false;}return id==19 && fault!=31;}
bool polaris_mmio_hold_acquire(PolarisMmioHold *h,PolarisMmioBinding *b,u64 id,Process *p,u64 *out){(void)h;(void)b;(void)p;if(id!=19 || fault==23)return false;held=true;*out=23;return true;}
bool polaris_mmio_prepare_vm(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;if(!vm && !engine && !joint && !pipe_state){++unexpected;return false;}return id==19 && fault!=31;}
bool polaris_mmio_prepare_engine(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;if(!engine && !joint && !pipe_state){++unexpected;return false;}return id==19 && fault!=32;}
static bool emit(u32 value,u32 *out){
 ++reads;
 if(surfaces){
  if(fault>=1000 && fault<1272 && reads==(u32)(fault-999))return false;
  if(fault>=1272 && fault<1544 && reads==(u32)(fault-1271))value=~0U;
  if(fault>=1544 && fault<1674 && reads==(u32)(fault-1407))value^=1;
  if(fault>=1674 && fault<1680 && reads==(u32)(fault-1673))value^=1;
  if(fault>=1680 && fault<1686 && reads==(u32)(fault-1413))value^=1;
  if(fault>=1686 && fault<1692){u32 at=10+(fault-1686)*POLARIS_SURFACE_FIELDS;
   if(reads==at+1 || reads==at+1+POLARIS_SURFACE_SAMPLE)value^=1;}
  *out=value;return true;
 }
 if(engine){
  if(fault>=400 && fault<486 && reads==(u32)(fault-399))return false;
  if(fault>=486 && fault<572 && reads==(u32)(fault-485))value=~0U;
  if(fault>=572 && fault<601 && reads==(u32)(fault-528))value^=1;
  if(fault>=601 && fault<607 && reads==(u32)(fault-520))value^=1;
  if(fault>=607 && fault<615 && reads==(u32)(fault-534))value^=1;
  if(fault>=615 && fault<633){u32 n=fault-615,at=n<2?11+n:19+n-2;if(reads==at+1)value^=1;}
  *out=value;return true;
 }
 if(vm){
  if(fault>=200 && fault<270 && reads==(u32)(fault-199))return false;
  if(fault>=270 && fault<340 && reads==(u32)(fault-269))value=~0U;
  if(fault>=340 && fault<369 && reads==(u32)(fault-304))value^=1;
  if(fault>=369 && fault<375 && reads==(u32)(fault-304))value^=1;
  *out=value;return true;
 }
 if(fault>=100 && fault<124 && reads==(u32)(fault-99))return false;
 if(fault>=124 && fault<148 && reads==(u32)(fault-123))value=~0U;
 if(fault>=148 && fault<160 && reads==(u32)(fault-135))value^=1;
 if(fault>=160 && fault<166 && reads==(u32)(fault-159))value^=1;
 *out=value;return true;
}
bool polaris_mmio_read_memory_held(PolarisMmioHold *h,u64 id,Process *p,PolarisMemoryField f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(1,0,f,id,out);
 if(surfaces){
  if(!held || id!=23 || reads<6 || reads>=266 || (reads-6)%POLARIS_SURFACE_SAMPLE>=4 || f!=(reads-6)%POLARIS_SURFACE_SAMPLE){++unexpected;return false;}
  const u32 values[4]={0xF5FFF400U,0xF4000000U,8192,0};return emit(values[f],out);
 }
 if(engine){
  if(!held || id!=23 || reads<6 || reads>=80 || (reads-6)%37>=4 || f!=(reads-6)%37){++unexpected;return false;}
  const u32 values[4]={0xF5FFF400U,0xF4000000U,8192,0};return emit(values[f],out);
 }
 if(vm){
  if(!held || id!=23 || reads<6 || reads>=64 || (reads-6)%29>=4 || f!=(reads-6)%29){++unexpected;return false;}
  const u32 values[4]={0xF5FFF400U,0xF4000000U,8192,0};return emit(values[f],out);
 }
 if(reservation){
  if(!held || id!=23 || reads<6 || reads>=18 || (reads-6)%6>=4 || f!=(reads-6)%6){++unexpected;return false;}
  const u32 values[4]={0xF5FFF400U,0xF4000000U,8192,0};return emit(values[f],out);
 }
 if(!held || id!=23 || f!=reads%4)return false;
 ++reads;if(fault>=40 && fault<48 && reads==(u32)(fault-39))return false;
 const u32 values[4]={0xF4FFF400U,0xF4000000U,4096,0x3D000};*out=values[f];
 if(fault>=48 && fault<56 && reads==(u32)(fault-47))*out=~0U;
 if(fault>=56 && fault<60 && reads==(u32)(fault-51))*out^=1;
 return true;
}
bool polaris_mmio_read_vm_held(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(2,0,f,id,out);
 if(engine){
  if(!held || id!=23 || reads<10 || reads>=80 || (reads-6)%37<4 || (reads-6)%37>=29 || f!=(reads-10)%37){++unexpected;return false;}
  const u32 values[3]={0x0C0B8602,0x00FFFED8,0x00FFFED8};return emit(f<3?values[f]:0,out);
 }
 if(!vm || !held || id!=23 || reads<10 || reads>=64 || (reads-6)%29<4 || f!=(reads-10)%29){++unexpected;return false;}
 return emit(f+1,out);
}
bool polaris_mmio_read_engine_held(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(3,0,f,id,out);
 if(!engine || !held || id!=23 || reads<35 || reads>=80 || (reads-6)%37<29 || f!=(reads-35)%37){++unexpected;return false;}
 const u32 values[8]={0,8,0x15000000,0x50000000,0,0,1,1};return emit(values[f],out);
}
bool polaris_mmio_read_reservation_held(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(4,0,f,id,out);
 if(!reservation || !held || id!=23 || reads<6 || reads>=18 || (reads-6)%6<4 || f!=(reads-6)%6-4){++unexpected;return false;}
 return emit(f?0x4000300U:0U,out);
}
bool polaris_rom_memory_copy(const BootInfo *b,u64 out[5]){
 (void)b;++rom_calls;
 if((!reservation && !joint) || mapped || held || cap_live){++unexpected;return false;}
 if(fault==(joint?35:32))return false;
 out[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;out[1]=32ULL<<48;
 out[2]=out[3]=0;out[4]=32768;
 if(fault==(joint?36:33))out[4]++;
 return true;
}
bool polaris_mmio_close(PolarisMmioBinding *b){(void)b;return fault!=24;}
bool polaris_mmio_hold_release(PolarisMmioHold *h,u64 n){(void)h;if(n!=23 || fault==28)return false;held=false;return true;}
bool polaris_mmio_cleanup(PolarisMmioBinding *b){(void)b;if(held || fault==29)return false;mapped=false;return true;}
void device_mmio_store32(u64 a,u32 v){(void)a;(void)v;++stores;}
/* Any accidental route into the unrelated link/timing operations fails. */
bool polaris_mmio_prepare_links(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;(void)id;++unexpected;return false;}
bool polaris_mmio_read_held(PolarisMmioHold *h,u64 id,Process *p,u32 n,PolarisDisplayRegister f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(0,n,f==POLARIS_REG_CRTC_CONTROL?0:~0U,id,out);
 if(surfaces){
  if(!held || id!=23 || (reads>=6 && reads<266) || reads>=272 || n!=(reads<6?reads:reads-266) || f!=POLARIS_REG_CRTC_CONTROL){++unexpected;return false;}
  return emit(n?0x80400310U:0x80410311U,out);
 }
 if(engine){
  if(!held || id!=23 || (reads>=6 && reads<80) || reads>=86 || n!=(reads<6?reads:reads-80) || f!=POLARIS_REG_CRTC_CONTROL){++unexpected;return false;}
  return emit(n?0x80400310U:0x80410311U,out);
 }
 if(vm){
  if(!held || id!=23 || (reads>=6 && reads<64) || reads>=70 || n!=(reads<6?reads:reads-64) || f!=POLARIS_REG_CRTC_CONTROL){++unexpected;return false;}
  return emit(n?0x80400310U:0x80410311U,out);
 }
 if(!reservation || !held || id!=23 || (reads>=6 && reads<18) || reads>=24 || n!=(reads<6?reads:reads-18) || f!=POLARIS_REG_CRTC_CONTROL){++unexpected;return false;}
 return emit(n?0:0x80410311U,out);
}
bool polaris_mmio_read_surface_held(PolarisMmioHold *h,u64 id,Process *p,u32 n,u32 f,u32 *out){
 (void)h;(void)p;
 if(joint)return joint_read(5,n,f,id,out);
 u32 at=(reads-6)%POLARIS_SURFACE_SAMPLE;
 if(!surfaces || !held || id!=23 || reads<10 || reads>=266 || at<4 || n!=(at-4)/POLARIS_SURFACE_FIELDS || f!=(at-4)%POLARIS_SURFACE_FIELDS){++unexpected;return false;}
 u32 value=0;
 if(f==POLARIS_REG_CRTC_CONTROL)value=n?0x80400310U:0x80410311U;
 if(!n)switch(f){
 case POLARIS_REG_GRPH_ENABLE:value=1;break;case POLARIS_REG_GRPH_CONTROL:value=2;break;
 case POLARIS_REG_PRIMARY_HIGH:value=0xF4;break;case POLARIS_REG_PITCH:case POLARIS_REG_X_END:value=1024;break;
 case POLARIS_REG_Y_END:value=768;break;default:break;
 }
 return emit(value,out);
}
bool polaris_mmio_read_link_held(PolarisMmioHold *h,u64 id,Process *p,u32 n,PolarisLinkRegister f,u32 *out){(void)h;(void)id;(void)p;(void)n;(void)f;(void)out;++unexpected;return false;}
#define DENY_FIELD(name) bool name(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){(void)h;(void)id;(void)p;(void)f;(void)out;++unexpected;return false;}
DENY_FIELD(polaris_mmio_read_timing_held)
DENY_FIELD(polaris_mmio_read_vertical_held)
DENY_FIELD(polaris_mmio_read_stream_held)
#define DENY_DECODE(name) bool name(const u32 *v,u64 *out){(void)v;(void)out;++unexpected;return false;}
DENY_DECODE(polaris_link_decode_copy)
DENY_DECODE(polaris_timing_decode_copy)
DENY_DECODE(polaris_vertical_decode_copy)
DENY_DECODE(polaris_stream_decode_copy)
int main(int argc,char **argv){
 pipe_state=argc>1 && !strcmp(argv[1],"pipe-state");
 joint=argc>1 && !strcmp(argv[1],"inventory");
 surfaces=argc>1 && !strcmp(argv[1],"surfaces");
 reservation=argc>1 && !strcmp(argv[1],"reservation");vm=argc>1 && !strcmp(argv[1],"vm");engine=argc>1 && !strcmp(argv[1],"engine");fault=argc>((reservation||vm||engine||surfaces||joint||pipe_state)?2:1)?atoi(argv[(reservation||vm||engine||surfaces||joint||pipe_state)?2:1]):0;
 BootInfo boot;memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;
 boot.framebuffer_size=0x300000;boot.framebuffer_width=boot.framebuffer_pixels_per_scanline=1024;
 boot.framebuffer_height=768;boot.framebuffer_pixel_format=1;
 boot.framebuffer_rom_size=0x1D000;
 if(fault==30)boot.framebuffer_width++;
 if(pipe_state)polaris_pipe_state_capture(&boot);else if(joint)polaris_inventory_capture(&boot);else if(surfaces)polaris_surfaces_capture(&boot);else if(engine)polaris_engine_capture(&boot);else if(vm)polaris_vm_capture(&boot);else if(reservation)polaris_reservation_capture(&boot);else polaris_memory_map_capture(&boot);
 if(pipe_state){
  bool failure=(fault>=1 && fault<=33) || fault==37 || (fault>=4000 && fault<4168);
  if(complete==failure || unexpected || stores || reads>84 || rom_calls || (fault==28 && (!held || !retained)) || (fault==29 && (!mapped || !retained)))return 1;
  if(!failure && (reads!=84 || held || mapped || cap_live))return 1;
  if(fault>=4000 && fault<4084 && reads!=(u32)(fault-3999))return 1;
  if(fault>=4084 && fault<4168 && reads!=(u32)(fault-4083))return 1;
  u32 prior_reads=reads,prior_creates=creates;query=true;polaris_pipe_state_data("");
  if(valid_record==failure || no_record==valid_record)return 1;
  polaris_pipe_state_data("0");if(!usage || reads!=prior_reads || creates!=prior_creates || unexpected)return 1;
  query=false;
  if(creates){polaris_pipe_state_capture(&boot);polaris_inventory_capture(&boot);polaris_surfaces_capture(&boot);polaris_engine_capture(&boot);polaris_vm_capture(&boot);polaris_reservation_capture(&boot);polaris_memory_map_capture(&boot);
   if(!retry || reads!=prior_reads || creates!=prior_creates || stores || unexpected)return 1;}
  return 0;
 }
 if(joint){
  bool failure=(fault>=1 && fault<=33) || fault==35 || fault==36 || (fault>=2000 && fault<2684);
  if(complete==failure || unexpected || stores || reads>342 || (fault==28 && (!held || !retained)) || (fault==29 && (!mapped || !retained)))return 1;
  if(!failure && (reads!=342 || rom_calls!=1 || held || mapped || cap_live))return 1;
  if(fault>=2000 && fault<2342 && reads!=(u32)(fault-1999))return 1;
  if(fault>=2342 && fault<2684 && reads!=(u32)(fault-2341))return 1;
  u32 prior_reads=reads,prior_creates=creates;
  query=true;polaris_inventory_data("");
  if(valid_record==failure || no_record==valid_record)return 1;
  for(u32 n=0;n<22;++n){char index[16];snprintf(index,sizeof(index),"%u",n);chunk_record=false;polaris_inventory_data(index);if(chunk_record!=valid_record)return 1;}
  polaris_inventory_data("22");
  if(!usage || reads!=prior_reads || creates!=prior_creates || stores || unexpected)return 1;
  query=false;
  if(creates){
   polaris_inventory_capture(&boot);polaris_surfaces_capture(&boot);polaris_engine_capture(&boot);
   polaris_vm_capture(&boot);polaris_reservation_capture(&boot);polaris_memory_map_capture(&boot);
   if(!retry || reads!=prior_reads || creates!=prior_creates)return 1;
  }
  return 0;
 }
 bool failure=(fault>=1 && fault<=30) || (surfaces?(fault>=1000 && fault<1692):engine?(fault==31 || fault==32 || (fault>=400 && fault<607) || (fault>=615 && fault<633)):vm?(fault==31 || (fault>=200 && fault<375)):reservation?(fault>=31 && fault<=33) || (fault>=100 && fault<166):(fault>=40 && fault<60));
 if(complete==failure || reads>(surfaces?272U:engine?86U:vm?70U:reservation?24U:8U) || stores || unexpected || (fault==28 && (!held || !retained)) ||
    (fault==29 && (!mapped || !retained))){fprintf(stderr,"capture fault=%d complete=%d reads=%u held=%d mapped=%d retained=%d\n",fault,complete,reads,held,mapped,retained);return 1;}
 u32 old_reads=reads,old_creates=creates;
 query=true;polaris_surfaces_data("");
 if(valid_record!=(surfaces && !failure) || no_record==valid_record)return 1;
 for(u32 n=0;n<17;++n){char index[16];snprintf(index,sizeof(index),"%u",n);chunk_record=false;polaris_surfaces_data(index);if(chunk_record!=valid_record)return 1;}
 polaris_surfaces_data("17");if(!usage || reads!=old_reads || creates!=old_creates || stores || unexpected)return 1;
 query=false;
 if(creates){
  if(surfaces){polaris_surfaces_capture(&boot);if(!retry || reads!=old_reads || creates!=old_creates)return 1;}
  polaris_engine_capture(&boot);
  if(reads!=old_reads || creates!=old_creates)return 1;
  polaris_vm_capture(&boot);
  if(reads!=old_reads || creates!=old_creates)return 1;
  polaris_memory_map_capture(&boot);
  if(!retry || reads!=old_reads || creates!=old_creates){fputs("capture replay FAILED\n",stderr);return 1;}
  polaris_reservation_capture(&boot);
  if(reads!=old_reads || creates!=old_creates){fputs("mixed capture replay FAILED\n",stderr);return 1;}
 }
 if(!failure && (reads!=(surfaces?272U:engine?86U:vm?70U:reservation?24U:8U) || rom_calls!=(reservation?1U:0U)))return 1;
 if(surfaces && fault>=1000 && fault<1272 && reads!=(u32)(fault-999))return 1;
 if(surfaces && fault>=1272 && fault<1544 && reads!=(u32)(fault-1271))return 1;
 if(surfaces && fault>=1674 && fault<1680 && reads!=6)return 1;
 if(!vm && fault>=100 && fault<124 && reads!=(u32)(fault-99))return 1;
 if(!vm && fault>=124 && fault<148 && reads!=(u32)(fault-123))return 1;
 if(!vm && fault>=148 && fault<160 && reads!=24)return 1;
 if(!vm && fault>=160 && fault<166 && reads!=6)return 1;
 if(reservation && (fault==32 || fault==33) && rom_calls!=1)return 1;
 if(reservation && fault!=32 && fault!=33 && failure && (fault<148 || fault>=160) && rom_calls)return 1;
 if(engine && fault>=400 && fault<486 && reads!=(u32)(fault-399))return 1;
 if(engine && fault>=486 && fault<572 && reads!=(u32)(fault-485))return 1;
 if(engine && fault>=615 && fault<633 && reads!=35)return 1;
 if(vm && fault>=200 && fault<270 && reads!=(u32)(fault-199))return 1;
 if(vm && fault>=270 && fault<340 && reads!=(u32)(fault-269))return 1;
 puts("PASS: production memory capture bound/order/failure/cleanup/no-retry;mock MMIO only.");return 0;
}

bool polaris_mmio_prepare_inventory(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){
 (void)b;(void)v;(void)p;if(!joint && !pipe_state){++unexpected;return false;}return id==19 && fault!=33;
}
static bool joint_read(u32 kind,u32 unit,u32 field,u64 id,u32 *out){
 u32 index=reads,pos=index>=6?(index-6)%165:0;
 u32 expected=index<6 || index>=336?0:pos<4?1:pos<29?2:pos<37?3:pos<39?4:5;
 u32 eu=expected==0?(index<6?index:index-336):expected==5?(pos-39)/21:0;
 u32 ef=expected==0?0:expected==1?pos:expected==2?pos-4:expected==3?pos-29:expected==4?pos-37:(pos-39)%21;
 if(index>=342 || !held || id!=23 || kind!=expected || unit!=eu || field!=ef){++unexpected;return false;}
 u32 value=0;
 if(kind==0)value=unit?0x80400310:0x80410311;
 if(kind==1){const u32 m[]={0xF5FFF400,0xF4000000,8192,0};value=m[field];}
 if(kind==2){const u32 m[]={0x0C0B8602,0x00FFFED8,0x00FFFED8};value=field<3?m[field]:0;}
 if(kind==3){const u32 m[]={0,8,0x15000000,0x50000000,0,0,1,1};value=m[field];}
 if(kind==4)value=field?0x04000300:0;
 if(kind==5){
  if(field==POLARIS_REG_CRTC_CONTROL)value=unit?0x80400310:0x80410311;
  if(!unit)switch(field){case POLARIS_REG_GRPH_ENABLE:value=1;break;case POLARIS_REG_GRPH_CONTROL:value=2;break;case POLARIS_REG_PRIMARY_HIGH:value=0xF4;break;case POLARIS_REG_PITCH:case POLARIS_REG_X_END:value=1024;break;case POLARIS_REG_Y_END:value=768;break;default:break;}
 }
 ++reads;
 if(fault>=2000 && fault<2342 && reads==(u32)(fault-1999))return false;
 if(fault>=2342 && fault<2684 && reads==(u32)(fault-2341))value=~0U;
 *out=value;return true;
}

bool polaris_mmio_prepare_pipe_state(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){
 (void)b;(void)v;(void)p;if(!pipe_state){++unexpected;return false;}return id==19 && fault!=37;
}
bool polaris_mmio_read_pipe_state_held(PolarisMmioHold *h,u64 id,Process *p,u32 pipe,PolarisPipeStateField field,u32 *out){
 (void)h;(void)p;u32 index=reads,n=index%42;
 if(!pipe_state || !held || id!=23 || index>=84 || pipe!=(n<18?n/3:(n-18)/4) || (u32)field!=(n<18?n%3:3+(n-18)%4)){++unexpected;return false;}
 ++reads;if(fault>=4000 && fault<4084 && index==(u32)(fault-4000))return false;
 u32 value=field==POLARIS_PIPE_PG_CONFIG || field==POLARIS_PIPE_GRPH_ENABLE?1:field==POLARIS_PIPE_CRTC?(pipe?0x80400310U:0x80410311U):0;
 *out=(fault>=4084 && fault<4168 && index==(u32)(fault-4084))?~0U:value;return true;
}
