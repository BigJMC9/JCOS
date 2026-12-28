#include "polaris_link.h"
#include "polaris_memory_map.h"
#include "polaris_reservation.h"
#include "polaris_vm.h"
#include "polaris_engine.h"
#include "polaris_surfaces.h"
#include "polaris_surface_record.h"
#include "polaris_inventory.h"
#include "polaris_pipe_state.h"
#include "terminal.h"
static PolarisSurfaceRecord surface_record;
static PolarisInventoryRecord inventory_record;
static PolarisPipeStateRecord pipe_state_record;
void polaris_pipe_state_data(const char *args){
 if(args && *args){terminal_writeln("USAGE: polaris-pipe-state-data");return;}
 u32 values[POLARIS_PIPE_STATE_LOADS],crc;
 if(!polaris_pipe_state_record_copy(&pipe_state_record,values,&crc)){
  terminal_writeln("POLARIS PIPE STATE DATA: NO VALIDATED RETAINED CAPTURE; NO GPU IO.");return;
 }
 terminal_write("POLARIS_PIPE_STATE_DATA V1 WORDS=84 CRC32=");terminal_write_hex(crc);terminal_write("\nDATA=");
 static const char hex[]="0123456789ABCDEF";
 for(u32 n=0;n<84;++n)for(s32 shift=28;shift>=0;shift-=4)terminal_putchar(hex[(values[n]>>(u32)shift)&15U]);
 terminal_writeln("\nEND_POLARIS_PIPE_STATE_DATA");
}
void polaris_inventory_data(const char *args){
 u32 index=0;bool chunk=args && *args;
 if(chunk && !polaris_inventory_record_index(args,&index)){
  terminal_writeln("USAGE: polaris-inventory-data [0..21]");return;
 }
 PolarisInventoryRecordInfo info;
 if(!polaris_inventory_record_info(&inventory_record,&info)){
  terminal_writeln("POLARIS INVENTORY DATA: NO VALIDATED RETAINED CAPTURE; NO GPU IO.");return;
 }
 if(!chunk){
  terminal_write("POLARIS_INVENTORY_DATA V1 WORDS=");terminal_write_u64(info.words);
  terminal_write(" CHUNKS=");terminal_write_u64(info.chunks);terminal_write(" CRC32=");terminal_write_hex(info.crc);
  terminal_writeln(" STATE=VALIDATED");return;
 }
 PolarisInventoryRecordChunk data;
 if(!polaris_inventory_record_chunk(&inventory_record,index,&data)){
  terminal_writeln("POLARIS INVENTORY DATA: RETAINED RECORD INVALID; NO GPU IO.");return;
 }
 terminal_write("POLARIS_INVENTORY_CHUNK V1 INDEX=");terminal_write_u64(data.index);
 terminal_write(" WORDS=");terminal_write_u64(data.count);terminal_write(" RECORD_CRC32=");terminal_write_hex(data.record_crc);
 terminal_write(" CRC32=");terminal_write_hex(data.crc);terminal_write("\nDATA=");
 static const char hex[]="0123456789ABCDEF";
 for(u32 n=0;n<data.count;++n)for(s32 shift=28;shift>=0;shift-=4)terminal_putchar(hex[(data.words[n]>>(u32)shift)&15U]);
 terminal_writeln("\nEND_POLARIS_INVENTORY_CHUNK");
}
void polaris_surfaces_data(const char *args){
 u32 index=0;bool chunk=args && *args;
 if(chunk && !polaris_surface_record_index(args,&index)){
  terminal_writeln("USAGE: polaris-surfaces-data [0..16]");return;
 }
 PolarisSurfaceRecordInfo info;
 if(!polaris_surface_record_info(&surface_record,&info)){
  terminal_writeln("POLARIS SURFACE DATA: NO VALIDATED RETAINED CAPTURE; NO GPU IO.");return;
 }
 if(!chunk){
  terminal_write("POLARIS_SURFACE_DATA V1 WORDS=");terminal_write_u64(info.words);
  terminal_write(" CHUNKS=");terminal_write_u64(info.chunks);terminal_write(" CRC32=");terminal_write_hex(info.crc);
  terminal_writeln(" STATE=VALIDATED");return;
 }
 PolarisSurfaceRecordChunk data;
 if(!polaris_surface_record_chunk(&surface_record,index,&data)){
  terminal_writeln("POLARIS SURFACE DATA: RETAINED RECORD INVALID; NO GPU IO.");return;
 }
 terminal_write("POLARIS_SURFACE_CHUNK V1 INDEX=");terminal_write_u64(data.index);
 terminal_write(" WORDS=");terminal_write_u64(data.count);terminal_write(" RECORD_CRC32=");terminal_write_hex(data.record_crc);
 terminal_write(" CRC32=");terminal_write_hex(data.crc);terminal_write("\nDATA=");
 static const char hex[]="0123456789ABCDEF";
 for(u32 n=0;n<data.count;++n)for(s32 shift=28;shift>=0;shift-=4)terminal_putchar(hex[(data.words[n]>>(u32)shift)&15U]);
 terminal_writeln("\nEND_POLARIS_SURFACE_CHUNK");
}
#ifndef JCOS_POLARIS_NATIVE_WRITE
#define JCOS_POLARIS_NATIVE_WRITE 0
#endif
#if JCOS_POLARIS_NATIVE_WRITE
#include "polaris_mmio.h"
#include "polaris_read_profile.h"
#include "display.h"
#include "framebuffer.h"
#include "serial.h"
#include "scheduler.h"
#include "timer.h"
#include "device_mmio.h"
#include "lib.h"
#include "polaris_rom.h"
static PciAssignment assignment;
static PolarisMmioBinding binding;
static PolarisMmioHold hold;
static CapabilityHandle cap;
static u64 hold_id;
static bool attempted;
static bool release(void){
 bool ok=true;
 if(polaris_mmio_binding_valid(&binding))ok=polaris_mmio_close(&binding) && ok;
 if(hold_id){if(polaris_mmio_hold_release(&hold,hold_id))hold_id=0;else ok=false;}
 if(pci_assignment_valid(&assignment) && pci_assignment_owner_process_id(&assignment) && pci_assignment_state(&assignment)!=PCI_ASSIGNMENT_QUARANTINED)
  ok=pci_assignment_force_quarantine(&assignment,process_kernel()->id) && ok;
 if(polaris_mmio_binding_valid(&binding))ok=polaris_mmio_cleanup(&binding) && ok;
 if(cap){if(capability_revoke(process_capabilities(process_kernel()),cap))cap=0;else ok=false;}
 if(pci_assignment_valid(&assignment) && !pci_assignment_owner_process_id(&assignment))ok=pci_assignment_destroy(&assignment) && ok;
 return ok;
}
static bool admitted(u64 start,u32 frequency){
 return frequency && timer_frequency()==frequency && timer_ticks()-start<(u64)frequency*2ULL &&
  serial_available() && framebuffer_firmware_valid() && device_mmio_interrupts_enabled();
}
static void capture(const BootInfo *boot,bool timing,bool vertical,bool stream){
 terminal_writeln(stream ? "POLARIS DP STREAM CAPTURE V1 / READ-ONLY; NO BLANK/UNBLANK":vertical ? "POLARIS VERTICAL PREFLIGHT V1 / READ-ONLY PLAN; NO GPU WRITES":timing ? "POLARIS TIMING CAPTURE V1 / READ-ONLY INHERITED TIMING OBSERVATION":"POLARIS LINK CAPTURE V1 / READ-ONLY INHERITED DIG OBSERVATION");
 if(attempted){terminal_writeln(vertical ? "REFUSED: ONE LINK/TIMING/VERTICAL ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.":timing ? "REFUSED: ONE LINK/TIMING ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.":"REFUSED: ONE LINK ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport profile;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 if(!boot || !polaris_read_profile_inspect(boot,&profile) || (profile.blockers&local) || !timer_initialized() || !timer_frequency() ||
  !scheduler_preemption_enabled() || !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
  boot->framebuffer_width!=1024 || boot->framebuffer_height!=768 || boot->framebuffer_pixels_per_scanline!=1024 || boot->framebuffer_pixel_format!=1){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 if(!device)return;attempted=true;
 terminal_writeln("ASSUMPTIONS: OPERATIONAL DCE DOMAIN, UNCHANGED FIRMWARE SCANOUT; NO HOTPLUG/POWER/RESET.");
 terminal_writeln(stream ? "PLAN: EXISTING 86 VALUES; TWO FIVE-FIELD STREAM/FIFO/FE/UPDATE SAMPLES.":vertical ? "PLAN: EXISTING 80 TIMING VALUES; TWO MIN/MAX/CONTROL SAMPLES IN EXISTING RO PAGE.":timing ? "PLAN: CRTC/DIG BRACKETS; TWO SAMPLES OF 14 FIXED CRTC0/FE2 TIMING FIELDS.":"PLAN: SIX CRTC BEFORE; TWO SAMPLES OF SEVEN BE PAIRS AND SIX FE CONTROLS; SIX CRTC AFTER.");
 terminal_writeln(stream ? "MAXIMUM 96 ORDERED DWORD LOAD ATTEMPTS; TWO-SECOND ADMISSION; NO BUS-TRANSACTION TIMEOUT.":vertical ? "MAXIMUM 86 ORDERED DWORD LOAD ATTEMPTS; TWO-SECOND ADMISSION; NO BUS-TRANSACTION TIMEOUT.":timing ? "MAXIMUM 80 ORDERED DWORD LOAD ATTEMPTS; TWO-SECOND ADMISSION; NO BUS-TRANSACTION TIMEOUT.":"MAXIMUM 52 ORDERED DWORD LOAD ATTEMPTS; TWO-SECOND ADMISSION; NO BUS-TRANSACTION TIMEOUT.");
 u32 values[POLARIS_STREAM_VALUES];const u32 count=stream ? POLARIS_STREAM_VALUES:vertical ? POLARIS_VERTICAL_VALUES:timing ? POLARIS_TIMING_VALUES:POLARIS_LINK_VALUES;k_memset(values,0,sizeof(values));u32 reads=0,frequency=timer_frequency();bool captured=false;
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
  !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
  !polaris_mmio_prepare_links(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
  !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 index=0;index<count;++index){
  if(!admitted(start,frequency))goto finish;
  if(index==6){
   u32 running=0;
   for(u32 i=0;i<6;++i){u32 enable=values[i]&0x10001U;if(enable && (enable!=0x10001U || (values[i]&0x1000000U)))goto finish;if(enable)++running;}
   if(running!=1){terminal_writeln("LINK CAPTURE REFUSED: UNIQUE STABLE RUNNING CRTC REQUIRED BEFORE DIG READS.");goto finish;}
  }
  if(timing && index==26 && !jcos_polaris_timing_read_admitted(values,26)){terminal_writeln("TIMING CAPTURE REFUSED: EXACT CRTC0-FE2-BE2/DP/CLOCK WITNESS REQUIRED.");goto finish;}
  if(vertical && index==80 && !jcos_polaris_vertical_read_admitted(values,80)){terminal_writeln("VERTICAL PREFLIGHT REFUSED: STABLE CRTC/DIG/STREAM WITNESS REQUIRED.");goto finish;}
  if(stream && index==86 && !jcos_polaris_stream_read_admitted(values,86)){terminal_writeln("STREAM CAPTURE REFUSED: EXACT ZERO-OVERRIDE TIMING PROFILE REQUIRED BEFORE EXTENDED READS.");goto finish;}
  terminal_write(stream ? "GPU STREAM READ #":vertical ? "GPU VERTICAL READ #":timing ? "GPU TIMING READ #":"GPU LINK READ #");terminal_write_u64(index+1);terminal_write(" INDEX=");terminal_write_u64(index);terminal_putchar('\n');
  if(!admitted(start,frequency))goto finish;
  ++reads;bool ok;
  u32 tail=timing ? 74:46;
  if(stream && index>=86)ok=polaris_mmio_read_stream_held(&hold,hold_id,process_kernel(),(index-86)%POLARIS_STREAM_FIELDS,&values[index]);
  else if(vertical && index>=80)ok=polaris_mmio_read_vertical_held(&hold,hold_id,process_kernel(),(index-80)%3,&values[index]);
  else if(index<6 || index>=tail){u32 pipe=index<6 ? index:index-tail;ok=polaris_mmio_read_held(&hold,hold_id,process_kernel(),pipe,POLARIS_REG_CRTC_CONTROL,&values[index]);}
  else if(timing && ((index>=26 && index<40) || (index>=60 && index<74))){u32 field=index<40 ? index-26:index-60;
   ok=polaris_mmio_read_timing_held(&hold,hold_id,process_kernel(),field,&values[index]);}
  else {u32 n=index<26 ? index-6:index-(timing ? 40:26),unit=n<14 ? n/2:n-14;PolarisLinkRegister field=n<14 ? (PolarisLinkRegister)(n%2):POLARIS_LINK_FRONTEND;
   ok=polaris_mmio_read_link_held(&hold,hold_id,process_kernel(),unit,field,&values[index]);}
  if(!ok || values[index]==~0U)goto finish;
  terminal_write("  VALUE=");terminal_write_hex(values[index]);terminal_putchar('\n');
  if(timing && (index==26 || index==60) && !(values[index]&POLARIS_TIMING_STREAM_MASK)){terminal_writeln("TIMING CAPTURE REFUSED: ENABLED DP STREAM REQUIRED BEFORE TIMING FIELDS.");goto finish;}
 }
 if(!admitted(start,frequency))goto finish;captured=true;
finish:
 terminal_write(stream ? "STREAM CAPTURE LOAD ATTEMPTS=":vertical ? "VERTICAL CAPTURE LOAD ATTEMPTS=":timing ? "TIMING CAPTURE LOAD ATTEMPTS=":"LINK CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned ? "LINK MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"LINK CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 if(!captured || !cleaned){k_memset(values,0,sizeof(values));terminal_writeln("LINK CAPTURE REFUSED/INCOMPLETE; NO DECODED OBSERVATION.");return;}

 u64 report[POLARIS_VERTICAL_WORDS];u32 words=stream ? POLARIS_STREAM_WORDS:vertical ? POLARIS_VERTICAL_WORDS:timing ? POLARIS_TIMING_WORDS:POLARIS_LINK_WORDS;
 bool decoded=stream ? polaris_stream_decode_copy(values,report):vertical ? polaris_vertical_decode_copy(values,report):timing ? polaris_timing_decode_copy(values,report):polaris_link_decode_copy(values,report);
 if(!decoded){terminal_writeln("LINK/TIMING DECODE SERVICE FAILED; CPU CLEANUP REQUIRED BEFORE REUSE.");return;}
 terminal_write(stream ? "RING3 STREAM STATUS=":vertical ? "RING3 VERTICAL STATUS=":timing ? "RING3 TIMING STATUS=":"RING3 LINK STATUS=");terminal_write_u64(report[0]&65535U);terminal_putchar('\n');
 for(u32 i=0;i<words;++i){terminal_write(stream ? " STREAM WORD ":vertical ? " VERTICAL WORD ":timing ? " TIMING WORD ":" LINK WORD ");terminal_write_u64(i);terminal_write(" VALUE=");terminal_write_hex(report[i]);terminal_putchar('\n');}
 if(stream){
  if(!(report[0]&65535U)){
   terminal_write("DP STREAM ENABLE=");terminal_write_u64((report[10]&POLARIS_STREAM_ENABLE_MASK)!=0);
   terminal_write(" STATUS=");terminal_write_u64((report[10]&POLARIS_STREAM_STATUS_MASK)!=0);
   terminal_write(" DEFER=");terminal_write_u64((report[10]&POLARIS_STREAM_DEFER_MASK)>>8);terminal_putchar('\n');
   terminal_write("STREAM RAW FIFO/FE/UPDATE PRESERVED; DIAGNOSTIC FLAGS=");terminal_write_hex(report[13]);terminal_putchar('\n');
  }
  terminal_writeln("COPIED OBSERVATION ONLY; NO RESTORATION RECIPE OR WRITE AUTHORITY.");return;
 }
 if(vertical){
  if(!(report[0]&65535U))terminal_writeln("PROPOSED VERTICAL TOTAL=1133; RESTORATION TOTAL=1125; DATA ONLY.");
  terminal_writeln("NO WRITE MAPPING/STORE/POLL/RETRY; RESTORATION EXECUTION NOT IMPLEMENTED OR QUALIFIED.");
  return;
 }
 if(!(report[0]&65535U)){
  terminal_write("OBSERVED CRTC=");terminal_write_u64((report[0]>>32)&255);terminal_write(" BACKEND=");terminal_write_u64((report[0]>>40)&255);
  terminal_write(" FRONTEND=");terminal_write_u64((report[0]>>48)&255);terminal_write(" RAW MODE=");terminal_write_u64(report[0]>>56);terminal_putchar('\n');
  if(timing){
   terminal_write("TIMING ACTIVE=");terminal_write_u64((report[1]>>16)&65535);terminal_putchar('x');terminal_write_u64((report[2]>>16)&65535);
   terminal_write(" TOTAL=");terminal_write_u64(report[1]&65535);terminal_putchar('x');terminal_write_u64(report[2]&65535);terminal_putchar('\n');
  }
 }
 terminal_writeln("COPIED READ-ONLY OBSERVATION ONLY; NO PORT/LINK SPEED/MODESETTING OR RESET QUALIFICATION.");

}
void polaris_link_capture_run(const BootInfo *boot){capture(boot,false,false,false);}
void polaris_timing_capture_run(const BootInfo *boot){capture(boot,true,false,false);}
void polaris_vertical_capture_run(const BootInfo *boot){capture(boot,true,true,false);}
void polaris_stream_capture_run(const BootInfo *boot){capture(boot,true,true,true);}
void polaris_memory_map_capture(const BootInfo *boot){
 terminal_writeln("POLARIS MEMORY MAP V1 / READ-ONLY SIZE AND APERTURE OBSERVATION");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: TWO FOUR-FIELD SAMPLES; MAXIMUM EIGHT ORDERED DWORD LOAD ATTEMPTS; NO RETRY.");
 terminal_writeln("RO/NX/UC PAGES; TWO-SECOND SOFTWARE ADMISSION; NOT A BUS-TRANSACTION TIMEOUT.");
 u32 samples[POLARIS_MEMORY_SAMPLES]={0},reads=0,frequency=timer_frequency();bool captured=false;
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 i=0;i<POLARIS_MEMORY_SAMPLES;++i){
  if(!admitted(start,frequency))goto finish;
  terminal_write("GPU MEMORY READ #");terminal_write_u64(i+1);terminal_write(" FIELD=");terminal_write_u64(i%POLARIS_MEMORY_FIELDS);terminal_putchar('\n');
  if(!admitted(start,frequency))goto finish;
  ++reads;
  if(!polaris_mmio_read_memory_held(&hold,hold_id,process_kernel(),(PolarisMemoryField)(i%POLARIS_MEMORY_FIELDS),&samples[i]) || samples[i]==~0U)goto finish;
  terminal_write(" VALUE=");terminal_write_hex(samples[i]);terminal_putchar('\n');
 }
 captured=admitted(start,frequency) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("MEMORY CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"MEMORY MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"MEMORY CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisMemoryMap result;
 if(!captured || !cleaned || !polaris_memory_map_decode(boot,&aperture,samples,&result)){
  k_memset(samples,0,sizeof(samples));terminal_writeln("MEMORY OBSERVATION REFUSED/INCOMPLETE; NO DECODED MAP.");return;
 }
 terminal_write("INSTALLED VRAM BYTES=");terminal_write_hex(result.installed_bytes);
 terminal_write(" GPU START=");terminal_write_hex(result.gpu_start);terminal_write(" END(EXCLUSIVE)=");terminal_write_hex(result.gpu_end);terminal_putchar('\n');
 terminal_write("CPU APERTURE BASE=");terminal_write_hex(result.aperture_cpu);terminal_write(" BYTES=");terminal_write_hex(result.aperture_bytes);
 terminal_write(" HDP GPU BASE=");terminal_write_hex(result.hdp_start);terminal_putchar('\n');
 terminal_write("RETAINED GOP OFFSET=");terminal_write_hex(result.gop_offset);terminal_write(" BYTES=");terminal_write_hex(result.gop_bytes);
 terminal_write(" MC_VM_FB_OFFSET RAW=");terminal_write_hex(result.raw_fb_offset);terminal_putchar('\n');
 terminal_writeln("MEMORY OBSERVATION COMPLETE; NO FREE-VRAM, OWNED-ARENA, ALLOCATION OR RELEASE AUTHORITY.");
}
void polaris_vm_capture(const BootInfo *boot){
 terminal_writeln("POLARIS VM INVENTORY V1 / READ-ONLY INHERITED CONFIGURATION; NO TABLE WALK");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: SIX CRTC BEFORE/AFTER; TWO FOUR-MEMORY/25-VM SAMPLES; MAXIMUM 70 LOAD ATTEMPTS.");
 terminal_writeln("OPERATIONAL GMC/DCE; NO HOTPLUG/POWER/RESET; RO/NX/UC; TWO-SECOND ADMISSION; NO BUS TIMEOUT.");
 u32 values[POLARIS_VM_LOADS],reads=0,frequency=timer_frequency();bool captured=false;
 k_memset(values,0,sizeof(values));
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_vm(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 i=0;i<POLARIS_VM_LOADS;++i){
  if(!admitted(start,frequency))goto finish;
  if(i==6 && !polaris_vm_prefix(values))goto finish;
  if((i==10 || i==10+POLARIS_VM_SAMPLE_FIELDS) && !polaris_vm_memory_prefix(boot,&aperture,values,i!=10))goto finish;
  terminal_write("GPU VM READ #");terminal_write_u64(i+1);terminal_write(" INDEX=");terminal_write_u64(i);terminal_putchar('\n');
  if(!admitted(start,frequency))goto finish;
  ++reads;bool ok;
  if(i<6 || i>=POLARIS_VM_LOADS-6)ok=polaris_mmio_read_held(&hold,hold_id,process_kernel(),i<6?i:i-(POLARIS_VM_LOADS-6),POLARIS_REG_CRTC_CONTROL,&values[i]);
  else {u32 f=(i-6)%POLARIS_VM_SAMPLE_FIELDS;ok=f<4?
    polaris_mmio_read_memory_held(&hold,hold_id,process_kernel(),(PolarisMemoryField)f,&values[i]):
    polaris_mmio_read_vm_held(&hold,hold_id,process_kernel(),f-4,&values[i]);}
  if(!ok || values[i]==~0U)goto finish;
  terminal_write(" VALUE=");terminal_write_hex(values[i]);terminal_putchar('\n');
 }
 captured=admitted(start,frequency) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("VM CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"VM MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"VM CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisVmObservation result;
 if(!captured || !cleaned || !polaris_vm_decode(boot,&aperture,values,&result)){
  k_memset(values,0,sizeof(values));terminal_writeln("VM OBSERVATION REFUSED/INCOMPLETE; NO CONFIGURATION REPORT.");return;
 }
 for(u32 f=0;f<POLARIS_VM_FIELDS;++f){
  u32 offset=0;(void)polaris_vm_offset(f,p->access.mmio_bytes,&offset);
  terminal_write("VM FIELD=");terminal_write_u64(f);terminal_write(" OFFSET=");terminal_write_hex(offset);
  terminal_write(" RAW=");terminal_write_hex(result.raw[f]);terminal_putchar('\n');
 }
 terminal_writeln("VM OBSERVATION COMPLETE; RAW CONFIGURATION ONLY; TABLE EXTENTS/OWNERSHIP UNPROVEN.");
 terminal_writeln("NO PTE WALK, VRAM CONTENT ACCESS, GPU STORE, ALLOCATION, COMPLETION OR REUSE AUTHORITY.");
}
void polaris_surfaces_capture(const BootInfo *boot){
 terminal_writeln("POLARIS DISPLAY SURFACES V1 / READ-ONLY; NO VRAM ACCESS");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: SIX CRTC BRACKETS; TWO FOUR-MEMORY/126-SURFACE SAMPLES; MAXIMUM 272 LOAD ATTEMPTS.");
 terminal_writeln("OPERATIONAL GMC/DCE REGISTER DOMAINS ASSUMED; NO HOTPLUG/POWER/RESET; RO/NX/UC; TWO-SECOND ADMISSION; NO BUS TIMEOUT.");
 u32 values[POLARIS_SURFACE_LOADS],reads=0,frequency=timer_frequency();bool captured=false;
 k_memset(values,0,sizeof(values));
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 i=0;i<POLARIS_SURFACE_LOADS;++i){
  if(!admitted(start,frequency))goto finish;
  if(i==6 && !polaris_reservation_prefix_admitted(values))goto finish;
  /* Keep the finite access ledger on serial without framebuffer scrolling
   * inside the admission interval. Report decoded fields after access closes. */
  serial_write("GPU SURFACE INDEX=");serial_write_u64(i);serial_write(" VALUE=");
  if(!admitted(start,frequency))goto finish;
  ++reads;bool ok;
  if(i<6 || i>=POLARIS_SURFACE_LOADS-6)
   ok=polaris_mmio_read_held(&hold,hold_id,process_kernel(),i<6?i:i-(POLARIS_SURFACE_LOADS-6),POLARIS_REG_CRTC_CONTROL,&values[i]);
  else {
   u32 f=(i-6)%POLARIS_SURFACE_SAMPLE;
   ok=f<4?polaris_mmio_read_memory_held(&hold,hold_id,process_kernel(),(PolarisMemoryField)f,&values[i]):
    polaris_mmio_read_surface_held(&hold,hold_id,process_kernel(),(f-4)/POLARIS_SURFACE_FIELDS,(f-4)%POLARIS_SURFACE_FIELDS,&values[i]);
  }
  if(!ok || values[i]==~0U)goto finish;
  serial_write_hex(values[i]);serial_write("\n");
 }
 captured=admitted(start,frequency) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("SURFACE CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"SURFACE MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"SURFACE CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisSurfacesObservation result;
 if(!captured || !cleaned || !polaris_surfaces_decode(boot,&aperture,values,&result)){
  k_memset(values,0,sizeof(values));terminal_writeln("SURFACE OBSERVATION REFUSED/INCOMPLETE; NO CONFIGURATION REPORT.");return;
 }
 if(!polaris_surface_record_publish(&surface_record,values,POLARIS_SURFACE_LOADS)){
  terminal_writeln("SURFACE RECORD RETENTION FAILED; NO ACCESS REOPEN OR REPLAY.");return;
 }
 terminal_writeln("SURFACE RAW RECORD RETAINED; polaris-surfaces-data READS RAM ONLY.");
 for(u32 pipe=0;pipe<6;++pipe){
  const PolarisSurfacePipe *p=&result.pipes[pipe];
  terminal_write("SURFACE PIPE=");terminal_write_u64(pipe);terminal_write(" FLAGS=");terminal_write_hex(p->flags);terminal_putchar('\n');
  for(u32 f=0;f<POLARIS_SURFACE_FIELDS;++f){
   terminal_write(" FIELD=");terminal_write_u64(f);terminal_write(" RAW=");terminal_write_hex(p->raw[f]);terminal_putchar('\n');
  }
  const PolarisSurfaceRange *ranges[]={&p->primary,&p->secondary,&p->cursor};
  for(u32 f=0;f<3;++f)if(ranges[f]->present){
   terminal_write(" RANGE=");terminal_write_u64(f);terminal_write(" GPU=");terminal_write_hex(ranges[f]->gpu);
   terminal_write(" OFFSET=");terminal_write_hex(ranges[f]->offset);terminal_write(" BYTES=");terminal_write_hex(ranges[f]->bytes);
   terminal_write(" VISIBLE=");terminal_write_u64(ranges[f]->in_aperture);terminal_putchar('\n');
  }
 }
 terminal_write("SURFACE UNRESOLVED PIPE MASK=");terminal_write_hex(result.unresolved_mask);terminal_putchar('\n');
 terminal_writeln("SURFACE OBSERVATION COMPLETE; STABLE SAMPLES ONLY; NO FREE-SPACE OR OWNERSHIP PROOF.");
 terminal_writeln("NO VRAM CONTENT ACCESS, GPU STORE, ALLOCATION, COMPLETION OR REUSE AUTHORITY.");
}
void polaris_engine_capture(const BootInfo *boot){
 terminal_writeln("POLARIS ENGINE INVENTORY V1 / READ-ONLY; NO HALT/RESET/ALLOCATION");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: SIX CRTC BEFORE/AFTER; TWO FOUR-MEMORY/25-VM/EIGHT-ENGINE SAMPLES; MAXIMUM 86 LOAD ATTEMPTS.");
 terminal_writeln("OPERATIONAL GMC/DCE/GC/SDMA REGISTER DOMAINS ASSUMED; NO HOTPLUG/POWER/RESET; RO/NX/UC; TWO-SECOND ADMISSION; NO BUS TIMEOUT.");
 u32 values[POLARIS_ENGINE_LOADS],reads=0,frequency=timer_frequency();bool captured=false;
 k_memset(values,0,sizeof(values));
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_vm(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_engine(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 i=0;i<POLARIS_ENGINE_LOADS;++i){
  if(!admitted(start,frequency))goto finish;
  if(i==6 && !polaris_vm_prefix(values))goto finish;
  if((i==10 || i==10+POLARIS_ENGINE_SAMPLE_FIELDS) && !polaris_engine_memory_prefix(boot,&aperture,values,i!=10))goto finish;
  if((i==35 || i==35+POLARIS_ENGINE_SAMPLE_FIELDS) && !polaris_engine_vm_prefix(values,i!=35))goto finish;
  terminal_write("GPU ENGINE READ #");terminal_write_u64(i+1);terminal_write(" INDEX=");terminal_write_u64(i);terminal_putchar('\n');
  if(!admitted(start,frequency))goto finish;
  ++reads;bool ok;
  if(i<6 || i>=POLARIS_ENGINE_LOADS-6)ok=polaris_mmio_read_held(&hold,hold_id,process_kernel(),i<6?i:i-(POLARIS_ENGINE_LOADS-6),POLARIS_REG_CRTC_CONTROL,&values[i]);
  else {u32 f=(i-6)%POLARIS_ENGINE_SAMPLE_FIELDS;ok=f<4?
    polaris_mmio_read_memory_held(&hold,hold_id,process_kernel(),(PolarisMemoryField)f,&values[i]):
    f<POLARIS_VM_SAMPLE_FIELDS?polaris_mmio_read_vm_held(&hold,hold_id,process_kernel(),f-4,&values[i]):
    polaris_mmio_read_engine_held(&hold,hold_id,process_kernel(),f-POLARIS_VM_SAMPLE_FIELDS,&values[i]);}
  if(!ok || values[i]==~0U)goto finish;
  terminal_write(" VALUE=");terminal_write_hex(values[i]);terminal_putchar('\n');
 }
 captured=admitted(start,frequency) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("ENGINE CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"ENGINE MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"ENGINE CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisEngineObservation result;
 if(!captured || !cleaned || !polaris_engine_decode(boot,&aperture,values,&result)){
  k_memset(values,0,sizeof(values));terminal_writeln("ENGINE OBSERVATION REFUSED/INCOMPLETE; NO CONFIGURATION REPORT.");return;
 }
 for(u32 f=0;f<POLARIS_ENGINE_FIELDS;++f){
  u32 offset=0;(void)polaris_engine_offset(f,p->access.mmio_bytes,&offset);
  terminal_write("ENGINE FIELD=");terminal_write_u64(f);terminal_write(" OFFSET=");terminal_write_hex(offset);
  terminal_write(" FIRST=");terminal_write_hex(result.raw[0][f]);terminal_write(" SECOND=");terminal_write_hex(result.raw[1][f]);terminal_putchar('\n');
 }
 terminal_write("ENGINE SNAPSHOT FLAGS FIRST=");terminal_write_hex(result.flags[0]);terminal_write(" SECOND=");terminal_write_hex(result.flags[1]);
 terminal_write(" CHANGED MASK=");terminal_write_hex(result.changed_mask);terminal_putchar('\n');
 terminal_writeln("ENGINE OBSERVATION COMPLETE; TWO SNAPSHOTS ONLY; NO ENGINE STOP OR COMPLETION PROOF.");
 terminal_writeln("NO HALT/RESET/VRAM ACCESS, GPU STORE, ALLOCATION, OWNERSHIP OR REUSE AUTHORITY.");
}
typedef struct {u64 start;u32 frequency,index;} InventoryContext;
static bool inventory_admit(void *context){
 InventoryContext *c=context;return admitted(c->start,c->frequency);
}
static bool inventory_read(void *context,const PolarisInventoryRead *r,u32 *out){
 InventoryContext *c=context;
 serial_write("GPU INVENTORY INDEX=");serial_write_u64(c->index++);serial_write(" VALUE=");
 if(!inventory_admit(c))return false;
 Process *owner=process_kernel();bool ok=false;
 switch(r->kind){
 case POLARIS_INVENTORY_CRTC:ok=polaris_mmio_read_held(&hold,hold_id,owner,r->unit,POLARIS_REG_CRTC_CONTROL,out);break;
 case POLARIS_INVENTORY_MEMORY:ok=polaris_mmio_read_memory_held(&hold,hold_id,owner,(PolarisMemoryField)r->field,out);break;
 case POLARIS_INVENTORY_VM:ok=polaris_mmio_read_vm_held(&hold,hold_id,owner,r->field,out);break;
 case POLARIS_INVENTORY_ENGINE:ok=polaris_mmio_read_engine_held(&hold,hold_id,owner,r->field,out);break;
 case POLARIS_INVENTORY_RESERVATION:ok=polaris_mmio_read_reservation_held(&hold,hold_id,owner,r->field,out);break;
 case POLARIS_INVENTORY_SURFACE:ok=polaris_mmio_read_surface_held(&hold,hold_id,owner,r->unit,r->field,out);break;
 }
 if(ok){serial_write_hex(*out);serial_write("\n");}return ok;
}
static bool pipe_state_read(void *p,u32 pipe,PolarisPipeStateField field,u32 *out){
 InventoryContext *c=p;bool ok=polaris_mmio_read_pipe_state_held(&hold,hold_id,process_kernel(),pipe,field,out);
 serial_write("GPU PIPE STATE INDEX=");serial_write_u64(c->index++);
 if(ok){serial_write(" VALUE=");serial_write_hex(*out);}serial_write("\n");return ok;
}
void polaris_pipe_state_capture(const BootInfo *boot){
 terminal_writeln("POLARIS PIPE POWER/UPDATE V1 / READ-ONLY; NO POWER TRANSITION");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;u32 values[84],reads=0;bool captured=false;
 terminal_writeln("PLAN: TWO SAMPLES; SIX POWER TRIPLES THEN SIX CRTC/GRPH/CURSOR/UPDATE GROUPS; MAXIMUM 84 LOAD ATTEMPTS.");
 terminal_writeln("ELEVEN EXISTING RO/NX/UC LEAVES; OPERATIONAL DOMAINS ASSUMED; TWO-SECOND ADMISSION; NO BUS TIMEOUT.");
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_vm(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_engine(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_inventory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_pipe_state(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 InventoryContext context={timer_ticks(),timer_frequency(),0};
 PolarisPipeStateIo io={&context,inventory_admit,pipe_state_read};
 captured=polaris_pipe_state_collect(&io,values,&reads) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("PIPE STATE CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();terminal_writeln(cleaned?"PIPE STATE MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"PIPE STATE CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisPipeStateObservation observation;
 if(!captured || !cleaned || !polaris_pipe_state_decode(values,&observation) || !polaris_pipe_state_record_publish(&pipe_state_record,values)){
  k_memset(values,0,sizeof(values));terminal_writeln("PIPE STATE REFUSED/INCOMPLETE; NO RECORD OR REPLAY.");return;
 }
 terminal_write("PIPE STATE RECORD WORDS=84 CRC32=");terminal_write_hex(polaris_pipe_state_crc(values));terminal_putchar('\n');
 terminal_write("CHANGED POWER MASK=");terminal_write_hex(observation.changed_power_mask);terminal_write(" DISPLAY MASK=");terminal_write_hex(observation.changed_display_mask);terminal_putchar('\n');
 for(u32 sample=0;sample<2;++sample){
  terminal_write("SAMPLE=");terminal_write_u64(sample);terminal_write(" UPDATE BUSY=");terminal_write_hex(observation.update_busy_mask[sample]);
  terminal_write(" UNKNOWN UPDATE=");terminal_write_hex(observation.update_unknown_mask[sample]);
  terminal_write(" RESERVED POWER=");terminal_write_hex(observation.reserved_power_mask[sample]);
  terminal_write(" STOPPED ENABLED=");terminal_write_hex(observation.stopped_enabled_mask[sample]);terminal_putchar('\n');
  for(u32 pipe=0;pipe<6;++pipe){const u32 *v=observation.raw[sample][pipe];
   terminal_write(" PIPE=");terminal_write_u64(pipe);terminal_write(" PG CONFIG=");terminal_write_hex(v[0]);terminal_write(" ENABLE=");terminal_write_hex(v[1]);terminal_write(" STATUS=");terminal_write_hex(v[2]);
   terminal_write(" PGFSM CODE=");terminal_write_u64(v[2]>>30);terminal_write(" DEBUG CODE=");terminal_write_u64((v[2]>>24)&3U);terminal_write(" UPDATE=");terminal_write_hex(v[6]);terminal_putchar('\n');
  }
 }
 terminal_writeln("PIPE STATE OBSERVATION COMPLETE; RETAINED RAM ONLY; NO RETRY OR ASSIGNMENT REUSE.");
 terminal_writeln("POWER ENCODINGS UNQUALIFIED; ALL FIVE STOP REQUIREMENTS RETAINED; NO STORE, DRAIN, ALLOCATION OR REUSE AUTHORITY.");
}
void polaris_inventory_capture(const BootInfo *boot){
 terminal_writeln("POLARIS JOINT MEMORY INVENTORY V1 / READ-ONLY; NO VRAM ACCESS");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: SIX CRTC BRACKETS; TWO SHARED MEMORY/VM/ENGINE/VGA/SURFACE SAMPLES; MAXIMUM 342 LOAD ATTEMPTS.");
 terminal_writeln("ELEVEN RO/NX/UC LEAVES; OPERATIONAL DOMAINS ASSUMED; NO HOTPLUG/POWER/RESET; TWO-SECOND ADMISSION; NO BUS TIMEOUT.");
 u32 values[POLARIS_INVENTORY_LOADS],reads=0;k_memset(values,0,sizeof(values));bool captured=false;
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_vm(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_engine(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_inventory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 InventoryContext context={timer_ticks(),timer_frequency(),0};
 PolarisInventoryIo io={&context,inventory_admit,inventory_read};
 captured=polaris_inventory_collect(boot,&aperture,&io,values,&reads) &&
  display_probe_read(device,&info) && display_probe_firmware_bar(boot,device,&info,0,&after) &&
  aperture.base==after.base && aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("INVENTORY CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"INVENTORY MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"INVENTORY CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 PolarisMemoryPlan plan;u64 rom[POLARIS_ROM_MEMORY_WORDS];
 if(!captured || !cleaned || !polaris_rom_memory_copy(boot,rom) ||
    !polaris_inventory_decode(boot,&aperture,values,rom,boot->framebuffer_rom_size,&plan) ||
    !polaris_inventory_record_publish(&inventory_record,values,POLARIS_INVENTORY_LOADS)){
  k_memset(values,0,sizeof(values));terminal_writeln("JOINT INVENTORY REFUSED/INCOMPLETE; NO PLAN OR REPLAY.");return;
 }
 terminal_write("INVENTORY RECORD WORDS=342 CRC32=");terminal_write_hex(polaris_inventory_crc(values));terminal_putchar('\n');
 terminal_writeln("JOINT RAW RECORD RETAINED; polaris-inventory-data READS RAM ONLY.");
 terminal_write("JOINT PLAN BLOCKERS=");terminal_write_hex(plan.blockers);terminal_write(" UNRESOLVED PIPES=");terminal_write_hex(plan.unresolved_pipes);
 terminal_write(" SOURCES=");terminal_write_u64(plan.source_count);terminal_write(" EXCLUSIONS=");terminal_write_u64(plan.exclusion_count);terminal_putchar('\n');
 for(u32 i=0;i<plan.exclusion_count;++i){terminal_write(" EXCLUSION OFFSET=");terminal_write_hex(plan.excluded[i].offset);terminal_write(" BYTES=");terminal_write_hex(plan.excluded[i].bytes);terminal_write(" SOURCES=");terminal_write_hex(plan.excluded[i].sources);terminal_putchar('\n');}
 terminal_write("CANDIDATE OFFSET=");terminal_write_hex(plan.candidate_offset);terminal_write(" BYTES=");terminal_write_hex(plan.candidate_bytes);terminal_putchar('\n');
 terminal_writeln("SHARED CAPTURE WINDOW ONLY; NOT ATOMIC OR AN IDLE-INTERVAL PROOF; ALL AUTHORITY BLOCKERS RETAINED.");
 terminal_writeln("NO GPU STORE, VRAM CONTENT ACCESS, ALLOCATION, DEVICE COMPLETION OR REUSE AUTHORITY.");
}
void polaris_reservation_capture(const BootInfo *boot){
 terminal_writeln("POLARIS RESERVATION V2 / READ-ONLY PRE-OS EXCLUSION PLAN; NO VRAM ACCESS");
 if(attempted){terminal_writeln("REFUSED: ONE LINK/TIMING/MEMORY ATTEMPT PER BOOT; NO RETRY OR ASSIGNMENT REUSE.");return;}
 PolarisReadReport readiness;const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
 const PolarisHardwareProfile *p=polaris_profile_qualified();
 if(!boot || !polaris_read_profile_inspect(boot,&readiness) || (readiness.blockers&local) ||
    !timer_initialized() || !timer_frequency() || !scheduler_preemption_enabled() ||
    !device_mmio_interrupts_enabled() || !serial_available() || !framebuffer_firmware_valid() ||
    !framebuffer_writers_idle() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
    boot->framebuffer_base!=p->surface.cpu_base || boot->framebuffer_size!=p->surface.bytes ||
    boot->framebuffer_width!=p->surface.width || boot->framebuffer_height!=p->surface.height ||
    boot->framebuffer_pixels_per_scanline!=p->surface.stride || boot->framebuffer_pixel_format!=p->surface.format){
  terminal_writeln("REFUSED: EXACT BOARD/GOP/BAR5/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
 }
 const PciDevice *device=0;
 for(u32 i=0;i<pci_device_count();++i){const PciDevice *d=pci_device(i);if(display_probe_matches_gop(boot,d)){if(device){terminal_writeln("REFUSED: AMBIGUOUS SELECTED DEVICE.");return;}device=d;}}
 DisplayProbeInfo info;BootDisplayBar aperture,after;
 if(!device || !display_probe_read(device,&info) || !display_probe_firmware_bar(boot,device,&info,0,&aperture)){
  terminal_writeln("REFUSED: COMPLETE CURRENT FIRMWARE BAR0 EXTENT REQUIRED.");return;
 }
 attempted=true;
 terminal_writeln("PLAN: SIX CRTC BEFORE/AFTER; TWO MEMORY/VGA/VIEWPORT SAMPLES; MAXIMUM 24 ORDERED LOAD ATTEMPTS.");
 terminal_writeln("RO/NX/UC; TWO-SECOND SOFTWARE ADMISSION; NO BUS TIMEOUT, RETRY, STORE OR ALLOCATION.");
 u32 values[POLARIS_RESERVATION_LOADS]={0},reads=0,frequency=timer_frequency();bool captured=false;
 if(!pci_assignment_create(&assignment,device) || !pci_assignment_claim_supervised(&assignment,&cap) ||
    !polaris_mmio_prepare_supervised(&binding,boot,&assignment,cap) ||
    !polaris_mmio_prepare_location(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_memory(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_prepare_reservation(&binding,boot,process_kernel(),polaris_mmio_binding_identity(&binding)) ||
    !polaris_mmio_hold_acquire(&hold,&binding,polaris_mmio_binding_identity(&binding),process_kernel(),&hold_id))goto finish;
 u64 start=timer_ticks();
 for(u32 i=0;i<POLARIS_RESERVATION_LOADS;++i){
  if(!admitted(start,frequency))goto finish;
  if(i==6 && !polaris_reservation_prefix_admitted(values))goto finish;
  terminal_write("GPU RESERVATION READ #");terminal_write_u64(i+1);terminal_write(" INDEX=");terminal_write_u64(i);terminal_putchar('\n');
  if(!admitted(start,frequency))goto finish;
  ++reads;bool ok;
  if(i<6 || i>=18)ok=polaris_mmio_read_held(&hold,hold_id,process_kernel(),i<6?i:i-18,POLARIS_REG_CRTC_CONTROL,&values[i]);
  else {u32 f=(i-6)%6;ok=f<4?polaris_mmio_read_memory_held(&hold,hold_id,process_kernel(),(PolarisMemoryField)f,&values[i]):
       polaris_mmio_read_reservation_held(&hold,hold_id,process_kernel(),f-4,&values[i]);}
  if(!ok || values[i]==~0U)goto finish;
  terminal_write(" VALUE=");terminal_write_hex(values[i]);terminal_putchar('\n');
 }
 captured=admitted(start,frequency) && display_probe_read(device,&info) &&
  display_probe_firmware_bar(boot,device,&info,0,&after) && aperture.base==after.base &&
  aperture.size==after.size && aperture.flags==after.flags && aperture.reserved==after.reserved;
finish:
 terminal_write("RESERVATION CAPTURE LOAD ATTEMPTS=");terminal_write_u64(reads);terminal_putchar('\n');
 bool cleaned=release();
 terminal_writeln(cleaned?"RESERVATION MMIO CLOSED/UNMAPPED; HOLD AND CAP REMOVED.":"RESERVATION CLEANUP RETAINED; NO ACCESS REOPEN OR REPLAY.");
 if(pci_assignment_valid(&assignment) && pci_assignment_state(&assignment)==PCI_ASSIGNMENT_QUARANTINED)
  terminal_writeln("INHERITED ASSIGNMENT QUARANTINED; ORDINARY RELEASE/REUSE NOT QUALIFIED.");
 u64 rom[POLARIS_ROM_MEMORY_WORDS];PolarisReservationPlan plan;
 if(!captured || !cleaned || !polaris_rom_memory_copy(boot,rom) ||
    !polaris_reservation_decode(boot,&aperture,values,rom,boot->framebuffer_rom_size,&plan)){
  terminal_writeln("RESERVATION OBSERVATION REFUSED/INCOMPLETE; NO CANDIDATE PLAN.");return;
 }
 terminal_write("VGA CONTROL=");terminal_write_hex(plan.vga_control);terminal_write(" VIEWPORT=");terminal_write_hex(plan.viewport);
 terminal_write(" PRE-OS BYTES=");terminal_write_hex(plan.pre_os_bytes);terminal_putchar('\n');
 terminal_write("CONSERVATIVE LOW EXCLUSION BYTES=");terminal_write_hex(plan.low_reserved_bytes);
 terminal_write(" DECLARED FIRMWARE OFFSET=");terminal_write_hex(plan.firmware_offset);terminal_write(" BYTES=");terminal_write_hex(plan.firmware_bytes);terminal_putchar('\n');
 terminal_write("DRIVER ACCESS RULE=");terminal_write_u64(plan.driver_rule);terminal_write(" OFFSET=");terminal_write_hex(plan.driver_offset);
 terminal_write(" BYTES=");terminal_write_hex(plan.driver_request_bytes);terminal_writeln("; DECLARATION ONLY; LIVE PLACEMENT UNVERIFIED.");
 for(u32 i=0;i<plan.exclusion_count;++i){
  terminal_write("EXCLUSION ");terminal_write_u64(i);terminal_write(" OFFSET=");terminal_write_hex(plan.exclusions[i].offset);
  terminal_write(" BYTES=");terminal_write_hex(plan.exclusions[i].bytes);terminal_putchar('\n');
 }
 terminal_write("CANDIDATE OFFSET=");terminal_write_hex(plan.candidate_offset);terminal_write(" BYTES=");terminal_write_hex(plan.candidate_bytes);
 terminal_write(" DRIVER REQUEST BYTES=");terminal_write_hex(plan.driver_request_bytes);terminal_putchar('\n');
 terminal_write("ALLOCATION BLOCKERS=");terminal_write_hex(plan.blockers);terminal_putchar('\n');
 terminal_writeln("RESERVATION PLAN COMPLETE; CANDIDATE IS UNOWNED; PHYSICAL ALLOCATION REFUSED.");
}
#else
void polaris_pipe_state_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS PIPE STATE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_inventory_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS JOINT INVENTORY: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_surfaces_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS SURFACES: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_engine_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS ENGINE INVENTORY: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_vm_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS VM INVENTORY: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_reservation_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS RESERVATION: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_memory_map_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS MEMORY MAP: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_stream_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS DP STREAM CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_vertical_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS VERTICAL PREFLIGHT: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_timing_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS TIMING CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_link_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS LINK CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
#endif
