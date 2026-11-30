/* Production diagnostic controller with injected CPU routing/lifetime failures.
 * The actual MMIO binding is tested separately; no device access here. */
#include <stdio.h>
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
static bool live,owned,mapped,held,complete,retained,retry,reservation,vm,engine,cap_live;
static Process owner={.id=77,.initialized=true,.kernel=true};
static PciDevice selected[2];
void terminal_write(const char *s){(void)s;}
void terminal_writeln(const char *s){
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
bool polaris_read_profile_inspect(const BootInfo *b,PolarisReadReport *r){
 (void)b;memset(r,0,sizeof(*r));r->blockers=fault==2?POLARIS_READ_BLOCK_TARGET:POLARIS_READ_UNQUALIFIED;return fault!=1;
}
bool timer_initialized(void){return fault!=3;}
u32 timer_frequency(void){return fault==4?0:100;}
u64 timer_ticks(void){return ++steps*(fault==5?200ULL:1ULL);}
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
bool polaris_mmio_prepare_vm(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;if(!vm && !engine){++unexpected;return false;}return id==19 && fault!=31;}
bool polaris_mmio_prepare_engine(PolarisMmioBinding *b,const BootInfo *v,Process *p,u64 id){(void)b;(void)v;(void)p;if(!engine){++unexpected;return false;}return id==19 && fault!=32;}
static bool emit(u32 value,u32 *out){
 ++reads;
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
 if(engine){
  if(!held || id!=23 || reads<10 || reads>=80 || (reads-6)%37<4 || (reads-6)%37>=29 || f!=(reads-10)%37){++unexpected;return false;}
  const u32 values[3]={0x0C0B8602,0x00FFFED8,0x00FFFED8};return emit(f<3?values[f]:0,out);
 }
 if(!vm || !held || id!=23 || reads<10 || reads>=64 || (reads-6)%29<4 || f!=(reads-10)%29){++unexpected;return false;}
 return emit(f+1,out);
}
bool polaris_mmio_read_engine_held(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){
 (void)h;(void)p;
 if(!engine || !held || id!=23 || reads<35 || reads>=80 || (reads-6)%37<29 || f!=(reads-35)%37){++unexpected;return false;}
 const u32 values[8]={0,8,0x15000000,0x50000000,0,0,1,1};return emit(values[f],out);
}
bool polaris_mmio_read_reservation_held(PolarisMmioHold *h,u64 id,Process *p,u32 f,u32 *out){
 (void)h;(void)p;
 if(!reservation || !held || id!=23 || reads<6 || reads>=18 || (reads-6)%6<4 || f!=(reads-6)%6-4){++unexpected;return false;}
 return emit(f?0x4000300U:0U,out);
}
bool polaris_rom_memory_copy(const BootInfo *b,u64 out[5]){
 (void)b;++rom_calls;
 if(!reservation || mapped || held || cap_live){++unexpected;return false;}
 if(fault==32)return false;
 out[0]=(12ULL<<48)|(0x9AF8ULL<<32)|0x05010000ULL;out[1]=32ULL<<48;
 out[2]=out[3]=0;out[4]=32768;
 if(fault==33)out[4]++;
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
 reservation=argc>1 && !strcmp(argv[1],"reservation");vm=argc>1 && !strcmp(argv[1],"vm");engine=argc>1 && !strcmp(argv[1],"engine");fault=argc>((reservation||vm||engine)?2:1)?atoi(argv[(reservation||vm||engine)?2:1]):0;
 BootInfo boot;memset(&boot,0,sizeof(boot));boot.framebuffer_base=0x50000000;
 boot.framebuffer_size=0x300000;boot.framebuffer_width=boot.framebuffer_pixels_per_scanline=1024;
 boot.framebuffer_height=768;boot.framebuffer_pixel_format=1;
 boot.framebuffer_rom_size=0x1D000;
 if(fault==30)boot.framebuffer_width++;
 if(engine)polaris_engine_capture(&boot);else if(vm)polaris_vm_capture(&boot);else if(reservation)polaris_reservation_capture(&boot);else polaris_memory_map_capture(&boot);
 bool failure=(fault>=1 && fault<=30) || (engine?(fault==31 || fault==32 || (fault>=400 && fault<607) || (fault>=615 && fault<633)):vm?(fault==31 || (fault>=200 && fault<375)):reservation?(fault>=31 && fault<=33) || (fault>=100 && fault<166):(fault>=40 && fault<60));
 if(complete==failure || reads>(engine?86U:vm?70U:reservation?24U:8U) || stores || unexpected || (fault==28 && (!held || !retained)) ||
    (fault==29 && (!mapped || !retained))){fprintf(stderr,"capture fault=%d complete=%d reads=%u held=%d mapped=%d retained=%d\n",fault,complete,reads,held,mapped,retained);return 1;}
 u32 old_reads=reads,old_creates=creates;
 if(creates){
  polaris_engine_capture(&boot);
  if(reads!=old_reads || creates!=old_creates)return 1;
  polaris_vm_capture(&boot);
  if(reads!=old_reads || creates!=old_creates)return 1;
  polaris_memory_map_capture(&boot);
  if(!retry || reads!=old_reads || creates!=old_creates){fputs("capture replay FAILED\n",stderr);return 1;}
  polaris_reservation_capture(&boot);
  if(reads!=old_reads || creates!=old_creates){fputs("mixed capture replay FAILED\n",stderr);return 1;}
 }
 if(!failure && (reads!=(engine?86U:vm?70U:reservation?24U:8U) || rom_calls!=(reservation?1U:0U)))return 1;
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
