#include "polaris_link.h"
#include "polaris_memory_map.h"
#include "polaris_reservation.h"
#include "polaris_vm.h"
#include "polaris_engine.h"
#include "terminal.h"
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
void polaris_engine_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS ENGINE INVENTORY: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_vm_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS VM INVENTORY: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_reservation_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS RESERVATION: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_memory_map_capture(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS MEMORY MAP: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_stream_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS DP STREAM CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_vertical_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS VERTICAL PREFLIGHT: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_timing_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS TIMING CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
void polaris_link_capture_run(const BootInfo *boot){(void)boot;terminal_writeln("POLARIS LINK CAPTURE: REFUSED; EXPLICIT HARDWARE BUILD PROFILE REQUIRED.");}
#endif
