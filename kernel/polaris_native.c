#include "polaris_native.h"
#include "terminal.h"
#ifndef JCOS_POLARIS_NATIVE_WRITE
#define JCOS_POLARIS_NATIVE_WRITE 0
#endif
#if JCOS_POLARIS_NATIVE_WRITE
#include "polaris_driver.h"
#include "polaris_link.h"
#include "graphics_supervisor.h"
#include "graphical_session.h"
#define PRESENTER_DRAIN_SECONDS 8ULL
#include "supervisor.h"
#include "polaris_mmio.h"
#include "polaris_observation.h"
#include "polaris_read_profile.h"
#include "polaris_vram.h"
#include "scanout_binding.h"
#include "display.h"
#include "framebuffer.h"
#include "device_mmio.h"
#include "timer.h"
#include "scheduler.h"
#include "serial.h"
#include "arch.h"
#include "lib.h"
typedef struct {
    bool vertical_ready,dp_ready;
    u32 snapshot[POLARIS_STREAM_VALUES];
    u64 report[POLARIS_VERTICAL_WORDS];
} PolarisRetainedRescueState;
typedef struct {
    PciAssignment assignment;
    PolarisMmioBinding binding;
    PolarisMmioHold hold;
    ScanoutBinding storage;
    PolarisDriver primary,rescue;
    GraphicsSupervisorSession policy;
    CapabilityHandle cap;
    PolarisDisplayRuntime runtime;
    const BootInfo *boot;
    u64 hold_id,output_id,start,last_heartbeat,challenge,heartbeats;
    u32 frequency,stage,diagnostic_mask;
    bool attempted,mutated,original_render,recovery_authorized,policy_closed;
    bool presenter_parked,recovery_pending,terminal_cleanup_pending;
    u64 recovery_started,recovery_output_id;
    bool reconnect_attempted,restart_attempted;
    PolarisDriver *writer;
    bool vtotal,dp;
    u32 vtotal_fault_prefix,rescue_fault_prefix;
    /* Kernel-retained originals: never mapped into either driver. */
    PolarisRetainedRescueState rescue_state;
} PolarisNativeSession;
static PolarisNativeSession g;
static void recover_native(bool induce);
static void resume_recovery(void);
static bool presenter_released(void);
static bool policy_close(void) {
    if (!g.policy.session || g.policy_closed) return true;
    g.policy_closed=true;
    u64 action;
    bool ok=graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_CLOSE,0,&action) &&
        action==GRAPHICS_POLICY_HEADLESS;
    if(!ok)g.policy.failed=true;
    return ok;
}
static bool stop_io(void) {
    bool ok=true;
    if (polaris_mmio_binding_valid(&g.binding)) ok=polaris_mmio_close(&g.binding) && ok;
    if (g.hold_id) {
        if (polaris_mmio_hold_release(&g.hold,g.hold_id)) g.hold_id=0; else ok=false;
    }
    if (polaris_mmio_binding_valid(&g.binding)) ok=polaris_mmio_cleanup(&g.binding) && ok;
    return ok;
}
static bool quarantine(void) {
    if (!pci_assignment_valid(&g.assignment)) return true;
    if (!pci_assignment_owner_process_id(&g.assignment)) return pci_assignment_destroy(&g.assignment);
    return pci_assignment_force_quarantine(&g.assignment,process_kernel()->id);
}
static bool drop_cap(void) {
    if (!g.cap) return true;
    if (!capability_revoke(process_capabilities(process_kernel()),g.cap)) return false;
    g.cap=0;return true;
}
static bool release_writer(PolarisDriver *d) {
    /* The live-service PID accessor returns zero after a fault. Keep the
     * original launch identity until its alias is gone and lease reclaimed. */
    u64 pid=d->process_id;
    if (!polaris_driver_stop(d)) return false;
    if (g.writer!=d) return true;
    DisplayLeaseState lease=display_direct_state();
    bool ok=lease==DISPLAY_LEASE_KERNEL || (lease==DISPLAY_LEASE_HANDOFF ? display_direct_abort() :
        lease==DISPLAY_LEASE_USER && display_direct_reclaim(pid));
    if (ok) g.writer=0;
    return ok;
}
static void failed(void) {
    g.recovery_pending=false;g.presenter_parked=false;g.terminal_cleanup_pending=false;
    if(g.storage.self)(void)scanout_binding_close(&g.storage);
    terminal_writeln("NATIVE OPERATION FAILED; STOPPING OWNERS / RETAINING DEVICE QUARANTINE.");
    if (g.output_id) (void)framebuffer_output_revoke(g.output_id);
    bool q=quarantine(),a=true;
    if (g.writer) a=release_writer(g.writer);
    bool b=polaris_driver_stop(&g.primary),c=polaris_driver_stop(&g.rescue);
    bool clean=stop_io();g.stage=3;
    bool cpu_closed=q&&a&&b&&c&&clean,idle=presenter_released();
    bool drained=cpu_closed&&idle;
    if (drained) drained=drop_cap();
    (void)policy_close();
    bool policy_stopped=!g.policy.failed || supervisor_stop_identity(g.policy.process_id,g.policy.thread_id);
    drained=policy_stopped&&drained;
    /* Only an otherwise complete CPU teardown may defer its final capability.
     * Ambiguous device/service cleanup is retained for explicit recovery. */
    g.terminal_cleanup_pending=cpu_closed&&policy_stopped&&!idle;
    if (framebuffer_firmware_valid() && !g.writer) terminal_set_render_enabled(g.original_render);
    terminal_writeln(drained ? "CPU RESOURCES DRAINED; GPU PARENT QUARANTINED; SERIAL CONTROL ACTIVE." :
        "CLEANUP INCOMPLETE; EXACT LEDGERS/PINS RETAINED; SERIAL CONTROL ACTIVE.");
}
static void request_rescue(bool induce) {
    if (g.stage!=1) {terminal_writeln("REFUSED: PRIMARY NATIVE STAGE REQUIRED; RESCUE IS ONE-SHOT.");return;}
    u64 action;
    if (!graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_REQUEST_RESCUE,0,&action) ||
        action!=GRAPHICS_POLICY_RECOVER) {failed();return;}
    g.recovery_authorized=true;
    recover_native(induce);
}
static bool admitted(void *unused) {
    (void)unused;
    return g.frequency && timer_frequency()==g.frequency &&
        timer_ticks()-g.start<(u64)g.frequency*2 && device_mmio_interrupts_enabled();
}
static bool wait_tick(void *unused) {
    (void)unused; u64 t=timer_ticks();
    for (u32 n=0;n<4000000U;++n) {
        if (!admitted(0)) return false;
        if (timer_ticks()!=t) return true;
        arch_pause();
    }
    return false;
}
static bool read_value(void *unused,PolarisRebindRead f,u32 *out) {
    (void)unused;
    static const u32 selectors[6]={POLARIS_REG_PRIMARY_LOW,POLARIS_REG_PRIMARY_HIGH,
        POLARIS_REG_CRTC_CONTROL,15+POLARIS_WITNESS_UPDATE,15+POLARIS_WITNESS_FLIP_CONTROL,15+POLARIS_WITNESS_FRAME_COUNT};
    if ((u32)f>=6 || !admitted(0)) return false;
    terminal_write("NATIVE READ OP=");terminal_write_u64(f);terminal_putchar('\n');
    bool ok=admitted(0) && polaris_mmio_rebind_read(&g.hold,g.hold_id,selectors[f],out);
    if (ok) {terminal_write(" VALUE=");terminal_write_hex(*out);terminal_putchar('\n');}
    return ok;
}
static bool write_value(void *unused,PolarisDisplayRegister f,u32 v) {
    (void)unused;
    terminal_write("GPU WRITE ");terminal_write_u64(f);terminal_write(" VALUE=");terminal_write_hex(v);terminal_putchar('\n');
    return admitted(0) && polaris_mmio_rebind_write(&g.hold,g.hold_id,f,v);
}
static bool execute(PolarisDriver *driver,PolarisProgramPlan *p) {
    if(!scanout_binding_admitted(&g.storage,driver->role==2))return false;
    PolarisProgramIo io;io.context=0;io.admitted=admitted;io.read=read_value;io.write=write_value;io.wait=wait_tick;
    PolarisProgramResult r;g.start=timer_ticks();g.frequency=timer_frequency();
    bool ok=polaris_driver_program(driver,p,&io,&r);
    terminal_writeln("RING3 SEQUENCER / INDEPENDENT KERNEL GATE; NO RAW REGISTER GRANT.");
    terminal_write("RING3 PROGRAM OWNER PID=");terminal_write_u64(driver->process_id);
    terminal_write(" INCARNATION=");terminal_write_u64(driver->connection.incarnation);terminal_putchar('\n');
    terminal_write("REBIND RESULT: WRITES ATTEMPTED=");terminal_write_u64(r.write_attempts);
    terminal_write(" READS=");terminal_write_u64(r.reads);terminal_write(" POLLS=");terminal_write_u64(r.polls);
    terminal_write(" FRAME DELTA=");terminal_write_u64(r.frame_delta);terminal_putchar('\n');
    return ok;
}
static bool vtotal_read(void *unused,u32 field,u32 *out){
 (void)unused;if(!admitted(0))return false;
 terminal_write("VTOTAL READ FIELD=");terminal_write_u64(field);terminal_putchar('\n');
 bool ok=admitted(0) && polaris_mmio_vtotal_read(&g.hold,g.hold_id,field,out);
 if(ok){terminal_write(" VALUE=");terminal_write_hex(*out);terminal_putchar('\n');}return ok;
}
static bool vtotal_write(void *unused,u32 field,u32 value){
 (void)unused;if(!admitted(0))return false;
 terminal_write("GPU VTOTAL WRITE FIELD=");terminal_write_u64(field);terminal_write(" VALUE=");terminal_write_hex(value);terminal_putchar('\n');
 return admitted(0) && polaris_mmio_vtotal_write(&g.hold,g.hold_id,field,value);
}
static bool execute_vtotal(PolarisDriver *driver,u32 fault){
 if(!scanout_binding_admitted(&g.storage,driver->role==2))return false;
 PolarisVtotalIo io;io.context=0;io.admitted=admitted;io.read=vtotal_read;io.write=vtotal_write;io.wait=wait_tick;PolarisVtotalResult r;
 g.start=timer_ticks();g.frequency=timer_frequency();
 bool ok=driver->role==2 && g.rescue_fault_prefix ?
     polaris_driver_rescue_vtotal_fault(driver,&io,g.rescue_fault_prefix,&r) :
     polaris_driver_vtotal(driver,&io,fault,&r);
 terminal_write("VTOTAL OWNER PID=");terminal_write_u64(driver->process_id);terminal_write(" INC=");terminal_write_u64(driver->connection.incarnation);
 terminal_write(" ROLE=");terminal_write_u64(driver->role);terminal_putchar('\n');
 terminal_write("VTOTAL RESULT: WRITES ATTEMPTED=");terminal_write_u64(r.write_attempts);
 terminal_write(" READ ATTEMPTS=");terminal_write_u64(r.read_attempts);terminal_write(" READS=");terminal_write_u64(r.reads);
 terminal_write(" POLLS=");terminal_write_u64(r.polls);terminal_write(" FRAME DELTA=");terminal_write_u64(r.frame_delta);
 terminal_writeln(ok?" COMPLETE=YES":" COMPLETE=NO; NO REPLAY");
 return ok;
}
static bool dp_read(void *unused,u32 field,u32 *out){
 (void)unused;if(!admitted(0))return false;
 terminal_write("DP READ FIELD=");terminal_write_u64(field);terminal_putchar('\n');
 bool ok=admitted(0) && polaris_mmio_dp_read(&g.hold,g.hold_id,field,out);
 if(ok){terminal_write(" VALUE=");terminal_write_hex(*out);terminal_putchar('\n');}return ok;
}
static bool dp_write(void *unused,u32 field,u32 value){
 (void)unused;if(!admitted(0))return false;
 terminal_write("GPU DP WRITE FIELD=");terminal_write_u64(field);terminal_write(" VALUE=");terminal_write_hex(value);terminal_putchar('\n');
 return admitted(0) && polaris_mmio_dp_write(&g.hold,g.hold_id,field,value);
}
static bool dp_wait(void *unused,bool prime){
 (void)unused;
 if(!g.frequency || g.frequency>POLARIS_DP_MAX_TIMER_HZ || !admitted(0))return false;
 u64 start=timer_ticks();u32 ticks=prime?POLARIS_DP_PRIME_TICKS:1;
 /* Count separate IRQ tick transitions,not elapsed time from a potentially
  * already pending first IRQ. Three transitions at <=1kHz exceed100us. */
 for(u32 i=0;i<ticks;++i)if(!wait_tick(0))return false;
 if(prime){terminal_write("DP PRIMING PIT TICKS=");terminal_write_u64(timer_ticks()-start);
  terminal_write(" HZ=");terminal_write_u64(g.frequency);terminal_writeln("; CONSERVATIVE >=100US; NO BUS TIMEOUT.");}
 return admitted(0);
}
static bool execute_dp(PolarisDriver *driver,u32 prefix){
 if(!scanout_binding_admitted(&g.storage,driver->role==2))return false;
 PolarisDpIo io;io.context=0;io.admitted=admitted;io.read=dp_read;io.write=dp_write;io.wait=dp_wait;PolarisDpResult result;
 g.start=timer_ticks();g.frequency=timer_frequency();
 bool ok=polaris_driver_dp(driver,&io,prefix,&result);
 terminal_write("DP OWNER PID=");terminal_write_u64(driver->process_id);terminal_write(" INC=");terminal_write_u64(driver->connection.incarnation);
 terminal_write(" ROLE=");terminal_write_u64(driver->role);terminal_putchar('\n');
 terminal_write("DP RESULT: WRITES ATTEMPTED=");terminal_write_u64(result.write_attempts);
 terminal_write(" READ ATTEMPTS=");terminal_write_u64(result.read_attempts);terminal_write(" READS=");terminal_write_u64(result.reads);
 terminal_write(" BLANK POLLS=");terminal_write_u64(result.blank_polls);terminal_write(" VERIFY POLLS=");terminal_write_u64(result.verify_polls);
 terminal_write(" WAITS=");terminal_write_u64(result.waits);terminal_write(" FRAME DELTA=");terminal_write_u64(result.frame_delta);
 terminal_writeln(ok?" COMPLETE=YES":" COMPLETE=NO; NO REPLAY");return ok;
}
static bool observe_vtotal(void){
 u32 *v=g.rescue_state.snapshot;g.frequency=timer_frequency();g.start=timer_ticks();
 for(u32 i=0;i<86;++i){
  if(!admitted(0))return false;
  if(i==6){u32 n=0;for(u32 p=0;p<6;++p){u32 e=v[p]&0x10001U;if(e && (e!=0x10001U || (v[p]&0x1000000U)))return false;if(e)++n;}if(n!=1)return false;}
  if(i==26 && !jcos_polaris_timing_read_admitted(v,26))return false;
  if(i==80 && !jcos_polaris_vertical_read_admitted(v,80))return false;
  terminal_write("VTOTAL PREFLIGHT READ #");terminal_write_u64(i+1);terminal_write(" INDEX=");terminal_write_u64(i);terminal_putchar('\n');
  if(!admitted(0))return false;bool ok;
  if(i>=80)ok=polaris_mmio_read_vertical_held(&g.hold,g.hold_id,process_kernel(),(i-80)%3,&v[i]);
  else if(i<6 || i>=74)ok=polaris_mmio_read_held(&g.hold,g.hold_id,process_kernel(),i<6?i:i-74,POLARIS_REG_CRTC_CONTROL,&v[i]);
  else if((i>=26 && i<40) || (i>=60 && i<74))ok=polaris_mmio_read_timing_held(&g.hold,g.hold_id,process_kernel(),i<40?i-26:i-60,&v[i]);
  else {u32 n=i<26?i-6:i-40;ok=polaris_mmio_read_link_held(&g.hold,g.hold_id,process_kernel(),n<14?n/2:n-14,n<14?(PolarisLinkRegister)(n%2):POLARIS_LINK_FRONTEND,&v[i]);}
  if(!ok || v[i]==~0U)return false;
  terminal_write(" VALUE=");terminal_write_hex(v[i]);terminal_putchar('\n');
  if((i==26 || i==60) && !(v[i]&1U))return false;
 }
 if(!admitted(0) || !jcos_polaris_vtotal_snapshot_admitted(v,86) || !polaris_vertical_decode_copy(v,g.rescue_state.report))return false;
 const u64 *r=g.rescue_state.report;
 const PolarisPipelineProfile *p=&g.runtime.profile->pipeline;
 if(r[0]!=p->vertical_report_head)return false;
 for(u32 i=0;i<8;++i)if(r[10+i]!=p->vertical_report_tail[i])return false;
 if(g.dp){
  for(u32 i=86;i<96;++i){
   if(!admitted(0))return false;
   terminal_write("DP PREFLIGHT READ #");terminal_write_u64(i+1);terminal_write(" FIELD=");terminal_write_u64((i-86)%5);terminal_putchar('\n');
   if(!admitted(0) || !polaris_mmio_read_stream_held(&g.hold,g.hold_id,process_kernel(),(i-86)%5,&v[i]) || v[i]==~0U)return false;
   terminal_write(" VALUE=");terminal_write_hex(v[i]);terminal_putchar('\n');
  }
  if(!admitted(0) || !jcos_polaris_dp_snapshot_admitted(v,96))return false;
  for(u32 i=0;i<10;++i)if(v[86+i]!=g.runtime.profile->dp.original[i%5])return false;
  g.rescue_state.dp_ready=true;
  terminal_writeln("DP ORIGINAL CONTROLS RETAINED IN KERNEL; SAME INHERITED LINK/MODE ONLY.");
 }
 g.rescue_state.vertical_ready=true;
 terminal_writeln("VTOTAL ZERO BASELINE AND RING3 PLAN RETAINED IN KERNEL BEFORE ANY GPU WRITE.");
 terminal_writeln("RO HOLD RETAINED FOR NATIVE OPERATION; DRIVER HAS NO MMIO MAPPING.");return true;
}
static bool initial_read(u32 pipe,u32 selector,u32 *v) {
    if (!admitted(0)) return false;
    terminal_write("NATIVE PREFLIGHT PIPE=");terminal_write_u64(pipe);
    terminal_write(" SELECTOR=");terminal_write_u64(selector);terminal_putchar('\n');
    if (!admitted(0)) return false;
    bool ok=false;
    if (g.mutated) ok=pipe==g.runtime.surface.pipe && polaris_mmio_rebind_read(&g.hold,g.hold_id,selector,v);
    else if (selector<15) ok=polaris_mmio_read_held(&g.hold,g.hold_id,process_kernel(),pipe,(PolarisDisplayRegister)selector,v);
    else if (selector<18) ok=polaris_mmio_read_witness_held(&g.hold,g.hold_id,process_kernel(),pipe,(PolarisPlaneWitnessRegister)(selector-15),v);
    else if (selector<20) ok=polaris_mmio_read_location_held(&g.hold,g.hold_id,process_kernel(),(PolarisLocationRegister)(selector-18),v);
    if (ok) {terminal_write(" VALUE=");terminal_write_hex(*v);terminal_putchar('\n');}
    return ok;
}
static bool observe(PolarisPlaneWitness *w) {
    g.runtime.surface_observed=false;
    u32 values[15],again[15],locations[2][2];
    g.frequency=timer_frequency();g.start=timer_ticks();
    if (!g.mutated) {
        PolarisObservationBatch b;polaris_observation_init(&b);
        for (u32 i=0;i<6;++i) {u32 p,f,v;
            if (!polaris_observation_next(&b,&p,&f) || !initial_read(p,f,&v) || !polaris_observation_accept(&b,v)) return false;
        }
        if (b.pipe!=g.runtime.surface.pipe) return false;
    }
    for (u32 sample=0;sample<2;++sample) {
        for (u32 f=0;f<2;++f) if (!initial_read(g.runtime.surface.pipe,18+f,&locations[sample][f])) return false;
        for (u32 f=0;f<3;++f) if (!initial_read(g.runtime.surface.pipe,15+f,&w->values[sample][f])) return false;
        u32 *row=sample ? again : values;
        for (u32 f=0;f<15;++f) if (!initial_read(g.runtime.surface.pipe,f,&row[f])) return false;
        if (!sample && !wait_tick(0)) return false;
    }
    for (u32 f=0;f<15;++f) if (values[f]!=again[f]) return false;
    PolarisVramObservation v;
    bool ok=!polaris_plane_blockers(w) && !w->values[0][0] && !w->values[1][0] &&
        polaris_vram_observe(g.boot,&g.runtime.aperture,values,locations[0],locations[1],&v) &&
        v.surface_gpu_address==g.runtime.surface.gpu_address && v.surface_cpu_address==g.runtime.framebuffer.physical_base;
    if(!ok)return false;
    ScanoutTranslation translation={v.surface_cpu_address,v.surface_gpu_address,v.surface_bytes,
        g.runtime.aperture.base,v.hdp_gpu_start,g.runtime.aperture.size};
    ScanoutMemoryBacking *backing=framebuffer_storage();
    if(g.mutated){
        if(!scanout_binding_matches(&g.storage,backing,&translation) ||
            !scanout_binding_admitted(&g.storage,true))return false;
    }else{
        if(!scanout_binding_import(&g.storage,backing,&g.assignment,process_kernel(),g.cap,&translation))return false;
        terminal_writeln("IMPORTED SCANOUT BOUND TO EXACT ASSIGNMENT / OBSERVED CPU-GPU SPAN; CHILD PERMANENT.");
    }
    g.runtime.observation=v;g.runtime.surface_observed=true;return true;
}
static bool show(PolarisDriver *d,bool rescue) {
    ProgramBorrowedMappingSpec mapping;FramebufferInfo info;u64 fb;
    if (!scanout_binding_admitted(&g.storage,rescue) || !d->process_id || managed_service_process_id(&d->service)!=d->process_id ||
        !framebuffer_native_install(&g.runtime.framebuffer,rescue,&g.output_id)) return false;
    g.writer=d;g.presenter_parked=false;
    if (!display_direct_prepare_native(g.output_id,POLARIS_NATIVE_FB_VA,&mapping,&info,&fb) ||
        mapping.physical_base!=g.runtime.framebuffer.physical_base || mapping.size!=g.runtime.surface.bytes ||
        !program_borrowed_set_writable(&d->service.program,managed_service_process_id(&d->service),true) ||
        !display_direct_commit(&d->service.program.process) || !polaris_driver_draw(d)) return false;
    g.last_heartbeat=timer_ticks();
    return true;
}
static void begin_native(const BootInfo *boot,bool vertical,u32 fault_prefix,u32 rescue_prefix,bool dp) {
    terminal_writeln("POLARIS NATIVE REBIND V1 / EXPLICIT SUPERVISED EXPERIMENT");
    if (g.attempted) {terminal_writeln("REFUSED: ONE NATIVE ATTEMPT PER BOOT; NO ASSIGNMENT REUSE.");return;}
    if((vertical && dp) || fault_prefix>(dp?5U:3U) || rescue_prefix>(dp?5U:3U) || (!(vertical || dp) && (fault_prefix || rescue_prefix)) || (fault_prefix && rescue_prefix))return;
    PolarisReadReport report;FramebufferInfo info;
    const PolarisHardwareProfile *profile=polaris_profile_qualified();
    const u32 local=POLARIS_READ_BLOCK_TARGET|POLARIS_READ_BLOCK_BAR_PLAN|POLARIS_READ_BLOCK_POWER|
        POLARIS_READ_BLOCK_CPU|POLARIS_READ_BLOCK_UART|POLARIS_READ_BLOCK_SCANOUT;
    if (!boot || !polaris_read_profile_inspect(boot,&report) || (report.blockers&local) ||
        !serial_available() || !timer_initialized() || (dp && (!timer_frequency() || timer_frequency()>POLARIS_DP_MAX_TIMER_HZ)) || !scheduler_preemption_enabled() ||
        !device_mmio_interrupts_enabled() || display_direct_state()!=DISPLAY_LEASE_KERNEL ||
        !framebuffer_firmware_valid() || !framebuffer_writers_idle() || !framebuffer_info(&info) ||
        !polaris_display_runtime_init(profile,&info,&g.runtime)) {
        terminal_writeln("REFUSED: EXACT BOARD/GOP/D0/CPU/SERIAL/KERNEL-LEASE PROFILE REQUIRED.");return;
    }
    const PciDevice *selected=0;
    for (u32 i=0;i<pci_device_count();++i) if (display_probe_matches_gop(boot,pci_device(i))) {
        if (selected) return;
        selected=pci_device(i);
    }
    if (!selected) return;
    g.attempted=true;g.boot=boot;g.original_render=terminal_render_enabled();g.vtotal=vertical;g.dp=dp;g.vtotal_fault_prefix=fault_prefix;g.rescue_fault_prefix=rescue_prefix;
    if(g.vtotal){terminal_write("POLARIS VERTICAL TIMING V1; PRIMARY FAULT PREFIX=");terminal_write_u64(fault_prefix);terminal_writeln("; FIXED ZERO RESTORATION BASELINE.");}
    if(g.rescue_fault_prefix){terminal_write("RESCUE RESTORATION FAULT ARMED AFTER STORE ACK=");terminal_write_u64(g.rescue_fault_prefix);terminal_writeln("; FAILED RESCUE MUST REMAIN HEADLESS; NO REPLAY.");}
    terminal_writeln("PROFILE: OPERATIONAL GPU / UNCHANGED INHERITED DP TIMING; NO HOTPLUG/POWER/RESET.");
    terminal_writeln("RECOVERY SCOPE: SOFTWARE OWNER FAILURE; NO NEW IRQ/DMA; NO GPU-HANG GUARANTEE.");
    DisplayProbeInfo inventory;
    if (!display_probe_read(selected,&inventory) || polaris_profile_detect(selected,&inventory)!=g.runtime.profile || !display_probe_firmware_bar(boot,selected,&inventory,0,&g.runtime.aperture)) goto fail;
    ProgramBorrowedMappingSpec mapping={0};
    mapping.physical_base=g.runtime.framebuffer.physical_base;mapping.size=g.runtime.framebuffer.size;mapping.virtual_base=POLARIS_NATIVE_FB_VA;mapping.flags=VM_UNCACHED;
    mapping.backing=framebuffer_storage();if(!mapping.backing)goto fail;
    if (!polaris_driver_reserve_profile(&g.primary,1,g.runtime.profile,&mapping) || !polaris_driver_reserve_profile(&g.rescue,2,g.runtime.profile,&mapping)) goto fail;
    terminal_writeln("PRIMARY AND SEPARATE RESCUE ELF/FONT/IPC/RO FRAMEBUFFER RESOURCES RESERVED.");
    terminal_write("CHECKED CPU LAYOUT ACKED BY BOTH RING3 DRIVERS: ");
    terminal_write_u64(g.runtime.surface.layout.width);terminal_putchar('x');terminal_write_u64(g.runtime.surface.layout.height);
    terminal_write(" STRIDE=");terminal_write_u64(g.runtime.surface.layout.stride_pixels);
    terminal_write(" FORMAT=");terminal_write_u64(g.runtime.surface.layout.pixel_format);
    terminal_write(" BACKING=");terminal_write_hex(g.runtime.surface.layout.backing_bytes);
    terminal_write(" REQUIRED=");terminal_write_hex(g.runtime.surface.layout.required_bytes);terminal_putchar('\n');
    if (!graphics_supervisor_begin(&g.policy)) goto fail;
    terminal_writeln("RING3 GRAPHICS POLICY SESSION ADMITTED; DEVICE AUTHORITY REMAINS KERNEL ENFORCED.");
    if (!pci_assignment_create(&g.assignment,selected) || !pci_assignment_claim_supervised(&g.assignment,&g.cap) ||
        !polaris_mmio_prepare_supervised(&g.binding,boot,&g.assignment,g.cap) ||
        !polaris_mmio_prepare_location(&g.binding,boot,process_kernel(),polaris_mmio_binding_identity(&g.binding)) ||
        !polaris_mmio_hold_acquire(&g.hold,&g.binding,polaris_mmio_binding_identity(&g.binding),process_kernel(),&g.hold_id)) goto fail;
    if(g.vtotal || g.dp){
        /* Optional location slot4 plus DIG slots5..7: same registered binding. */
        if(!polaris_mmio_hold_release(&g.hold,g.hold_id))goto fail;g.hold_id=0;
        if(!polaris_mmio_prepare_links(&g.binding,boot,process_kernel(),polaris_mmio_binding_identity(&g.binding)) ||
         !polaris_mmio_hold_acquire(&g.hold,&g.binding,polaris_mmio_binding_identity(&g.binding),process_kernel(),&g.hold_id) || !observe_vtotal())goto fail;
    }
    terminal_set_render_enabled(false);
    PolarisPlaneWitness witness;PolarisProgramPlan plan;
    if (!observe(&witness) || !polaris_driver_plan(&g.primary,1,&witness,&plan)) goto fail;
    if (!managed_service_idle(&g.rescue.service) || !scanout_binding_admitted(&g.storage,false) ||
        !display_retire_firmware_scanout()) goto fail;
    g.mutated=true;terminal_writeln(g.dp ?
        "GOP PERMANENTLY RETIRED BEFORE RW MMIO; TWO PLANE AND FIVE DP WRITES MAXIMUM PER ROUND." : g.vtotal ?
        "GOP PERMANENTLY RETIRED BEFORE RW MMIO; TWO ADDRESS AND THREE VERTICAL WRITES MAXIMUM." :
        "GOP PERMANENTLY RETIRED BEFORE RW MMIO; TWO FIXED ADDRESS WRITES ONLY.");
    if (!g.runtime.surface_observed || !scanout_binding_admitted(&g.storage,false) ||
        !polaris_mmio_enable_rebind(&g.hold,g.hold_id) || !execute(&g.primary,&plan)) goto fail;
    g.stage=1;
    u64 action;
    if (!graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_PRIMARY,0,&action) ||
        action!=GRAPHICS_POLICY_KEEP) goto fail;
    if(g.vtotal){
        if(!g.rescue_state.vertical_ready || !polaris_mmio_enable_vtotal(&g.hold,g.hold_id,g.rescue_state.snapshot))goto fail;
        if(!execute_vtotal(&g.primary,g.vtotal_fault_prefix)){
            terminal_writeln("PRIMARY VERTICAL OPERATION INCOMPLETE; REQUESTING FRESH RESCUE FROM RETAINED ZERO BASELINE.");request_rescue(false);return;
        }
        terminal_writeln("VERTICAL OVERRIDE REGISTER READBACK AND TWO-FRAME PROGRESS VERIFIED; EFFECTIVE RATE UNMEASURED.");
    }
    if(g.dp){
        if(!g.rescue_state.dp_ready || !polaris_mmio_enable_dp(&g.hold,g.hold_id,g.rescue_state.snapshot))goto fail;
        if(!execute_dp(&g.primary,g.vtotal_fault_prefix)){
            terminal_writeln("PRIMARY DP OPERATION INCOMPLETE; REQUESTING FRESH RESCUE FROM RETAINED CONTROLS.");request_rescue(false);return;
        }
        terminal_writeln("DP BLANK/UNBLANK READBACK AND TWO-FRAME PROGRESS VERIFIED; INHERITED MODE/LINK RETAINED.");
    }
    if (!show(&g.primary,false)) {request_rescue(false);return;}
    terminal_writeln("PRIMARY RING3 PATTERN ACTIVE; VERIFY MONITOR. USE polaris-rescue OVER SERIAL.");
    return;
fail:
    failed();
}
void polaris_native_begin(const BootInfo *boot){begin_native(boot,false,0,0,false);}
void polaris_native_begin_vtotal(const BootInfo *boot,u32 prefix){begin_native(boot,true,prefix,0,false);}
void polaris_native_begin_rescue_fault(const BootInfo *boot,u32 prefix){
    if(!prefix || prefix>3)return;
    begin_native(boot,true,0,prefix,false);
}
void polaris_native_begin_dp(const BootInfo *boot,u32 primary_prefix,u32 rescue_prefix){
    begin_native(boot,false,primary_prefix,rescue_prefix,true);
}
static bool presenter_released(void) {
    return graphical_session_drained() && display_direct_state()==DISPLAY_LEASE_KERNEL &&
        framebuffer_writers_idle();
}
static bool recovery_context_valid(void) {
    return timer_initialized() && g.frequency && timer_frequency()==g.frequency &&
        device_mmio_interrupts_enabled() && scheduler_preemption_enabled() &&
        supervisor_running() && supervisor_process_id()==g.policy.process_id &&
        supervisor_thread_id()==g.policy.thread_id &&
        managed_service_state(&g.rescue.service)==MANAGED_SERVICE_RUNNING &&
        managed_service_process_id(&g.rescue.service)==g.rescue.process_id;
}
static void resume_recovery(void) {
    if (!g.recovery_pending || !presenter_released() || !recovery_context_valid() ||
        !scanout_binding_admitted(&g.storage,true)) {failed();return;}
    /* Consume before arming; never retry an ambiguous register conversation. */
    g.recovery_pending=false;
    if (!polaris_mmio_arm_recovery(&g.hold,g.hold_id)) {failed();return;}
    terminal_writeln("OLD PRIMARY STOPPED/REAPED; MMIO PARENT STILL QUARANTINED; RESERVED RESCUE ENTERING.");
    if(g.vtotal){
        if(!g.rescue_state.vertical_ready || !execute_vtotal(&g.rescue,0)){failed();return;}
        terminal_writeln("FRESH RING3 RESCUE RESTORED ZERO VERTICAL OVERRIDE; ORIGINAL BASE TOTAL RETAINED.");
    }
    if(g.dp){
        if(!g.rescue_state.dp_ready || !execute_dp(&g.rescue,g.rescue_fault_prefix)){failed();return;}
        terminal_writeln("FRESH RING3 RESCUE REESTABLISHED DP BLANK/UNBLANK; ORIGINAL MODE/LINK RETAINED.");
    }
    PolarisPlaneWitness witness;PolarisProgramPlan plan;
    if (!observe(&witness) || !polaris_driver_plan(&g.rescue,2,&witness,&plan) ||
        !execute(&g.rescue,&plan) || !show(&g.rescue,true)) {failed();return;}
    g.stage=2;
    u64 action;
    if (!graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_RESCUED,0,&action) ||
        action!=GRAPHICS_POLICY_KEEP) {failed();return;}
    terminal_writeln("FRESH RING3 RESCUE PATTERN ACTIVE; VERIFY MONITOR. USE polaris-finish FOR CONSOLE.");
}
static void recover_native(bool induce) {
    if (g.stage!=1 || !g.recovery_authorized) {failed();return;}
    g.recovery_authorized=false;g.stage=4;g.recovery_output_id=g.output_id;
    /* Close new admission before stopping the backend. A GUI writable alias
     * belongs to its control thread: request no competing cleanup or IPC here. */
    if ((g.output_id && !framebuffer_output_revoke(g.output_id)) || !quarantine()) {failed();return;}
    IpcMessage q,r;k_memset(&q,0,sizeof(q));q.word_count=4;q.words[0]=POLARIS_NATIVE_HEADER(POLARIS_NATIVE_FAULT);
    if (induce) (void)managed_service_call(&g.primary.service,&g.primary.connection,&q,&r);
    if (!release_writer(&g.primary)) {failed();return;}
    g.presenter_parked=false;g.recovery_pending=true;g.recovery_started=timer_ticks();
    if (presenter_released()) {resume_recovery();return;}
    terminal_writeln("NATIVE OUTPUT REVOKED; WAITING FOR GUI OWNER TEARDOWN BEFORE RESCUE.");
    terminal_writeln("EIGHT-SECOND CPU DRAIN ADMISSION; NO GPU OPERATION WHILE ALIASES REMAIN.");
}
/* Explicit CPU-writer handoff; the backend and reserved rescue keep their
 * private control endpoints. Normal composition uses a separate service. */
static bool park_presenter(void) {
    PolarisDriver *d=g.stage==1 ? &g.primary : &g.rescue;
    if ((g.stage!=1 && g.stage!=2) || !scanout_binding_admitted(&g.storage,g.stage==2) || g.presenter_parked || g.writer!=d ||
        !framebuffer_output_matches(g.output_id) || !graphical_session_drained() ||
        display_direct_state()!=DISPLAY_LEASE_USER ||
        display_direct_owner_process_id()!=d->process_id ||
        !managed_service_idle(&d->service)) {
        terminal_writeln("REFUSED: IDLE NATIVE OWNER AND DRAINED GUI REQUIRED; NO HANDOFF.");return false;
    }
    /* Downgrade every borrowed PTE before reclaiming the CPU lease. A partial
     * downgrade failure stops the old process; it never admits a second writer. */
    if (!program_borrowed_set_writable(&d->service.program,d->process_id,false) ||
        !display_direct_reclaim(d->process_id)) {failed();return false;}
    g.writer=0;g.presenter_parked=true;terminal_set_render_enabled(true);
    terminal_writeln("NATIVE BACKEND RO; NORMAL GUI ADMITTED; RESERVED RESCUE AND HEARTBEATS RETAINED.");
    terminal_writeln("USE usershell THEN gui; GPU BUDGET UNCHANGED; ORIGINAL GOP REMAINS RETIRED.");
    return true;
}
void polaris_native_present(void) {(void)park_presenter();}
bool polaris_native_launch(const BootInfo *boot) {
    /* This entry cannot adopt/restart an existing backend or consume rescue.
     * Existing preparation admits Ring3 BEGIN/PRIMARY before handoff. */
    if (!boot || g.attempted || g.stage || !graphical_session_drained()) return false;
    polaris_native_begin(boot);
    if (g.stage!=1) return false;
    if (!recovery_context_valid() || g.challenge==~0ULL ||
        !polaris_driver_ping(&g.primary,++g.challenge)) {failed();return false;}
    return park_presenter();
}
bool polaris_native_restart(void) {
    if (g.stage!=1 || g.restart_attempted || !g.presenter_parked || g.writer ||
        !scanout_binding_admitted(&g.storage,false) ||
        !presenter_released() || !framebuffer_output_matches(g.output_id) ||
        !recovery_context_valid() || !polaris_mmio_binding_valid(&g.binding) ||
        managed_service_process_id(&g.primary.service)!=g.primary.process_id ||
        !managed_service_idle(&g.primary.service)) return false;
    g.restart_attempted=true; /* Consume before heartbeat/policy transport. */
    u64 old_pid=g.primary.process_id,old_inc=g.primary.connection.incarnation,output=g.output_id,action;
    if (g.challenge>~0ULL-2 || !polaris_driver_ping(&g.primary,++g.challenge) ||
        !polaris_driver_ping(&g.rescue,++g.challenge) ||
        !graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_RESTART_PRIMARY,
            GRAPHICS_POLICY_RESTART_FACTS,&action) || action!=GRAPHICS_POLICY_RESTART) goto fail;
    /* Stop proves all old CPU mappings/endpoints/pages drained before storage reuse.
     * The kernel-owned device binding,scanout allocation and rescue stay retained. */
    if (!polaris_driver_stop(&g.primary) || !presenter_released() ||
        !framebuffer_output_matches(output) || !recovery_context_valid()) goto fail;
    ProgramBorrowedMappingSpec m={0};
    m.physical_base=g.runtime.framebuffer.physical_base;m.size=g.runtime.framebuffer.size;m.virtual_base=POLARIS_NATIVE_FB_VA;m.flags=VM_UNCACHED;
    m.backing=framebuffer_storage();if(!m.backing)goto fail;
    if (!polaris_driver_reserve_profile(&g.primary,1,g.runtime.profile,&m) || g.primary.process_id==old_pid ||
        g.primary.connection.incarnation==old_inc || !polaris_driver_attach_retained(&g.primary,output) ||
        g.challenge>~0ULL-2 || !polaris_driver_ping(&g.primary,++g.challenge) ||
        !polaris_driver_ping(&g.rescue,++g.challenge) || !presenter_released() ||
        !framebuffer_output_matches(output) || !recovery_context_valid() ||
        !graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_PRIMARY_RESTARTED,0,&action) ||
        action!=GRAPHICS_POLICY_KEEP) goto fail;
    g.last_heartbeat=timer_ticks();
    terminal_write("PRIMARY CPU DRIVER RESTART OLD PID=");terminal_write_u64(old_pid);
    terminal_write(" INC=");terminal_write_u64(old_inc);terminal_write(" NEW PID=");terminal_write_u64(g.primary.process_id);
    terminal_write(" INC=");terminal_write_u64(g.primary.connection.incarnation);terminal_write(" OUTPUT=");terminal_write_u64(output);
    terminal_writeln("; RETAINED SCANOUT; NO GPU OPERATION.");return true;
fail:
    terminal_writeln("PRIMARY CPU DRIVER RESTART FAILED; NO RETRY OR GPU REARM.");failed();return false;
}
bool polaris_native_reconnect(u64 old_output) {
    /* Caller supplies a consumed ticket from the old GUI control thread,not a
     * userspace address. Check the exact recovery epoch before any RPC. */
    if (!old_output || g.stage!=2 || g.reconnect_attempted || g.presenter_parked ||
        !scanout_binding_admitted(&g.storage,true) ||
        g.recovery_output_id!=old_output || g.output_id<=old_output ||
        !framebuffer_output_matches(g.output_id) || !graphical_session_drained() ||
        !framebuffer_writers_idle() || !recovery_context_valid() ||
        g.writer!=&g.rescue || display_direct_state()!=DISPLAY_LEASE_USER ||
        display_direct_owner_process_id()!=g.rescue.process_id ||
        !managed_service_idle(&g.rescue.service)) {
        terminal_writeln("GUI RECONNECT REFUSED: EXACT LOST OUTPUT AND DRAINED NEW RESCUE REQUIRED.");return false;
    }
    /* Consume before transport;an ambiguous policy/heartbeat reply is not replayed. */
    g.reconnect_attempted=true;
    u64 action;
    if (g.challenge==~0ULL || !polaris_driver_ping(&g.rescue,++g.challenge) ||
        !graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_CLIENT_RECONNECT,
            GRAPHICS_POLICY_RECONNECT_FACTS,&action) || action!=GRAPHICS_POLICY_CONNECT) {
        terminal_writeln("GUI RECONNECT POLICY/HEARTBEAT FAILED; NO RETRY.");failed();return false;
    }
    terminal_writeln("RING3 POLICY AUTHORIZED ONE FRESH GUI CONNECTION; NO GPU OPERATION.");
    return park_presenter();
}
void polaris_native_rescue(void) {request_rescue(true);}
void polaris_native_poll(void) {
    if (g.stage==3 && g.terminal_cleanup_pending) {
        if (presenter_released()) {
            /* Consume once. No service RPC, MMIO, assignment or GUI cleanup. */
            g.terminal_cleanup_pending=false;
            terminal_writeln(drop_cap() ?
                "TERMINAL GUI OWNERS DRAINED; RETAINED CPU CAPABILITY RELEASED; NO GPU OPERATION." :
                "TERMINAL CPU CAPABILITY RELEASE FAILED; RETAINED FOR EXPLICIT CLEANUP; NO GPU RETRY.");
        }
        return;
    }
    if (g.stage==4 && g.recovery_pending) {
        if (!recovery_context_valid() || timer_ticks()-g.recovery_started>=(u64)g.frequency*PRESENTER_DRAIN_SECONDS) {
            terminal_writeln("RESCUE ADMISSION FAILED; GUI/CPU OWNERSHIP NOT PROVEN DRAINED; NO GPU RETRY.");failed();return;
        }
        if (presenter_released()) {
            terminal_writeln("GUI OWNERS RELEASED; RESERVED RESCUE MAY PROCEED.");resume_recovery();
        }
        return;
    }
    if (g.stage!=1 && g.stage!=2) return;
    if(!scanout_binding_admitted(&g.storage,g.stage==2)) {
        terminal_writeln("IMPORTED SCANOUT ASSIGNMENT IDENTITY LOST; FAILING CLOSED.");failed();return;
    }
    if(!framebuffer_output_matches(g.output_id)) {
        terminal_writeln("NATIVE OUTPUT GENERATION LOST; FAILING CLOSED.");failed();return;
    }
    if(!supervisor_running() || supervisor_process_id()!=g.policy.process_id ||
        supervisor_thread_id()!=g.policy.thread_id) {
        terminal_writeln("RING3 GRAPHICS POLICY IDENTITY LOST; FAILING CLOSED.");failed();return;
    }
    if (!timer_initialized() || !g.frequency || timer_frequency()!=g.frequency ||
        !device_mmio_interrupts_enabled() || !scheduler_preemption_enabled()) {failed();return;}
    bool primary=g.stage==1 && managed_service_state(&g.primary.service)==MANAGED_SERVICE_RUNNING;
    bool rescue=managed_service_state(&g.rescue.service)==MANAGED_SERVICE_RUNNING;
    bool healthy=rescue && (g.stage==2 || primary),probed=false,pp=false,rp=false;
    u64 facts=(primary ? GRAPHICS_POLICY_PRIMARY_LIVE : 0) |
        (rescue ? GRAPHICS_POLICY_RESCUE_LIVE : 0);
    u64 now=timer_ticks();
    if (healthy) {
        if (now-g.last_heartbeat<(u64)g.frequency) return;
        g.last_heartbeat=now;
        if (g.challenge==~0ULL) {failed();return;}
        if (g.stage==1) pp=polaris_driver_ping(&g.primary,++g.challenge);
        if (g.challenge==~0ULL) {failed();return;}
        rp=polaris_driver_ping(&g.rescue,++g.challenge);
        probed=true;
        facts|=GRAPHICS_POLICY_PROBED | (pp ? GRAPHICS_POLICY_PRIMARY_PONG : 0) |
            (rp ? GRAPHICS_POLICY_RESCUE_PONG : 0);
    }
    u64 action;
    if (!graphics_supervisor_request(&g.policy,GRAPHICS_POLICY_OBSERVE,facts,&action)) {
        terminal_writeln("RING3 GRAPHICS POLICY UNAVAILABLE/STALE; FAILING CLOSED.");failed();return;
    }
    if (action==GRAPHICS_POLICY_KEEP) {
        /* A faulty policy cannot retain a known-dead/nonresponding CPU writer. */
        if (!healthy || (probed && (!rp || (g.stage==1 && !pp)))) {failed();return;}
        if (probed) ++g.heartbeats;
        return;
    }
    terminal_write("RING3 GRAPHICS POLICY ACTION=");terminal_write_u64(action);terminal_putchar('\n');
    if (action==GRAPHICS_POLICY_RECOVER && g.stage==1 && rescue && (!probed || rp)) {
        terminal_writeln(primary ? "PRIMARY HEARTBEAT FAILED; RING3 POLICY REQUESTED RESERVED RESCUE." :
            "PRIMARY TERMINAL OUTCOME; RING3 POLICY REQUESTED RESERVED RESCUE.");
        g.recovery_authorized=true;recover_native(false);return;
    }
    if (action==GRAPHICS_POLICY_HEADLESS) {
        terminal_writeln("RING3 GRAPHICS POLICY SELECTED HEADLESS; NO FURTHER GPU OPERATION.");
    } else terminal_writeln("RING3 GRAPHICS POLICY ACTION REFUSED BY KERNEL STAGE/LIVENESS GUARD.");
    failed();
}
static void diagnostic(u32 role,bool spin,bool probe) {
    PolarisDriver *d=role==1 ? &g.primary : &g.rescue;
    if ((role!=1 && role!=2) || (role==1 ? g.stage!=1 : g.stage!=2) ||
        (g.writer!=d && !g.presenter_parked) || (g.diagnostic_mask&(1U<<role))) {
        terminal_writeln("REFUSED: ONE DIAGNOSTIC PER ACTIVE PRIMARY/RESCUE; NO GPU RETRY.");return;
    }
    g.diagnostic_mask|=1U<<role;
    if (!polaris_driver_diagnostic(d,spin)) {
        terminal_writeln("DIAGNOSTIC DELIVERY/ACK FAILED; RETAINING QUARANTINE.");failed();return;
    }
    if(probe) {
        PolarisDriverProgress p;
        bool progress=polaris_driver_console_progress(d,spin,&p);
        terminal_putchar('\n');
        terminal_write("INDEPENDENT RING3 CONSOLE PID=");terminal_write_u64(p.console_process_id);
        terminal_write(" INC=");terminal_write_u64(p.console_incarnation);
        terminal_write(" WRITES BEFORE=");terminal_write_u64(p.writes_before);
        terminal_write(" AFTER=");terminal_write_u64(p.writes_after);
        terminal_writeln(progress ? " PROGRESS: PASS" : " PROGRESS: FAILED");
        if (!progress) {failed();return;}
    }
    terminal_writeln(spin ? "SPIN ACKNOWLEDGED; WATCHDOG WILL OBSERVE UNRESPONSIVE DRIVER." :
        "FAULT ACKNOWLEDGED; WATCHDOG WILL OBSERVE DRIVER EXIT.");
}
void polaris_native_diagnostic(u32 role,bool spin) {diagnostic(role,spin,true);}
void polaris_native_background_diagnostic(u32 role,bool spin) {diagnostic(role,spin,false);}
bool polaris_native_can_diagnostic(u32 role) {
    if(role==3)return (g.stage==1 || g.stage==2) && !(g.diagnostic_mask&8U);
    return (role==1 ? g.stage==1 : role==2 && g.stage==2) && !(g.diagnostic_mask&(1U<<role));
}
bool polaris_native_terminal(void) {return !g.attempted || (g.stage==3 && !g.terminal_cleanup_pending);}
void polaris_native_abort(void) {if(g.attempted)failed();}
static void policy_diagnostic(bool spin,bool probe) {
    if((g.stage!=1 && g.stage!=2) || (!g.writer && !g.presenter_parked) || (g.diagnostic_mask&8U) ||
        supervisor_process_id()!=g.policy.process_id || supervisor_thread_id()!=g.policy.thread_id) {
        terminal_writeln("REFUSED: ONE POLICY DIAGNOSTIC DURING ACTIVE NATIVE OUTPUT.");return;
    }
    g.diagnostic_mask|=8U;
    bool injected=spin ? supervisor_test_spin() : supervisor_test_fault();
    PolarisDriverProgress p;
    PolarisDriver *active=g.stage==1 ? &g.primary : &g.rescue;
    bool progress=injected && (!probe || polaris_driver_console_progress(active,false,&p));
    if(!injected){terminal_writeln("POLICY DIAGNOSTIC DELIVERY FAILED; FAILING CLOSED.");failed();return;}
    if(!progress){terminal_writeln("POLICY FAILURE INDEPENDENT CONSOLE WORK: FAILED");failed();return;}
    if(probe) {
        terminal_write("POLICY FAILURE CONSOLE PID=");terminal_write_u64(p.console_process_id);
        terminal_write(" INC=");terminal_write_u64(p.console_incarnation);
        terminal_write(" WRITES BEFORE=");terminal_write_u64(p.writes_before);
        terminal_write(" AFTER=");terminal_write_u64(p.writes_after);terminal_writeln(" PROGRESS: PASS");
    }
    terminal_writeln(spin ? "POLICY SPIN ACKNOWLEDGED; INDEPENDENT WORKER WILL FAIL CLOSED." :
        "POLICY FAULT OBSERVED; INDEPENDENT WORKER WILL FAIL CLOSED.");
}
void polaris_native_policy_diagnostic(bool spin) {policy_diagnostic(spin,true);}
void polaris_native_background_policy_diagnostic(bool spin) {policy_diagnostic(spin,false);}
void polaris_native_status(void) {
    terminal_write("POLARIS STATUS: STAGE=");terminal_write_u64(g.stage);
    terminal_write(" HEARTBEATS=");terminal_write_u64(g.heartbeats);
    terminal_write(" DIAGNOSTIC MASK=");terminal_write_hex(g.diagnostic_mask);terminal_putchar('\n');
    terminal_writeln("ONCE-PER-BOOT GPU BUDGET; STATUS PERFORMS NO GPU IO.");
    terminal_write("STORAGE BINDING VALID=");terminal_write(scanout_binding_valid(&g.storage)?"YES":"NO");
    terminal_write(" CLOSED=");terminal_write(g.storage.closed?"YES":"NO");
    terminal_write(" ASSIGNMENT=");terminal_write_u64(g.storage.assignment_id);
    terminal_write(" ARENA=");terminal_write_u64(g.storage.arena_id);
    terminal_write(" BLOCK=");terminal_write_u64(g.storage.block);terminal_putchar('\n');
    terminal_write("STORAGE CPU=");terminal_write_hex(g.storage.translation.cpu_base);
    terminal_write(" GPU=");terminal_write_hex(g.storage.translation.gpu_base);
    terminal_write(" BYTES=");terminal_write_hex(g.storage.translation.bytes);
    terminal_write(" ASSIGNMENT CHILDREN=");terminal_write_u64(pci_assignment_child_count(&g.assignment));
    terminal_writeln("; RETAINED IMPORT; NO DEVICE COMPLETION/FREE/REUSE.");
    terminal_write("DP MODE=");terminal_write(g.dp?"YES":"NO");terminal_write(" RETAINED DP BASELINE=");terminal_writeln(g.rescue_state.dp_ready?"YES":"NO");
    terminal_write("VERTICAL MODE=");terminal_write(g.vtotal?"YES":"NO");terminal_write(" RETAINED ZERO BASELINE=");terminal_writeln(g.rescue_state.vertical_ready?"YES":"NO");
    terminal_write("RESCUE VERTICAL FAULT PREFIX=");terminal_write_u64(g.rescue_fault_prefix);terminal_putchar('\n');
    terminal_write("PRIMARY CPU RESTART ATTEMPTED=");terminal_writeln(g.restart_attempted ? "YES" : "NO");
    terminal_write("SUPERVISED GUI: BACKEND RO=");terminal_write(g.presenter_parked ? "YES" : "NO");
    terminal_write(" RESCUE WAIT=");terminal_writeln(g.recovery_pending ? "YES" : "NO");
    terminal_write("TERMINAL CPU DRAIN WAIT=");terminal_writeln(g.terminal_cleanup_pending ? "YES" : "NO");
}
void polaris_native_finish(void) {
    if (g.stage!=1 && g.stage!=2) {terminal_writeln("NO VALIDATED NATIVE/RESCUE OUTPUT TO FINISH.");return;}
    if (!graphical_session_drained()) {terminal_writeln("REFUSED: GUI OWNER MUST FINISH CLEANUP FIRST.");return;}
    if (!release_writer(g.stage==1 ? &g.primary : &g.rescue) ||
        !polaris_driver_stop(&g.primary) || !polaris_driver_stop(&g.rescue) ||
        !quarantine() || !stop_io() || !drop_cap() || !policy_close()) {failed();return;}
    (void)scanout_binding_close(&g.storage);
    g.stage=3;g.presenter_parked=false;terminal_set_render_enabled(true);
    terminal_writeln("VALIDATED NATIVE/RESCUE CONSOLE RECLAIMED; ORIGINAL GOP REMAINS RETIRED.");
    terminal_writeln("GPU PARENT QUARANTINED; NO DMA/IRQ/RESET OR NEW MODE CLAIM.");
}
bool polaris_native_power_prepare(void) {
    if (!g.attempted) return true;
    if (!graphical_session_drained()) return false;
    g.recovery_pending=false;g.presenter_parked=false;
    g.stage=3; /* Power transition never initiates another GPU operation. */
    if(g.storage.self)(void)scanout_binding_close(&g.storage);
    if (g.writer && !release_writer(g.writer)) return false;
    if (!polaris_driver_stop(&g.primary) || !polaris_driver_stop(&g.rescue) ||
        !quarantine() || !stop_io() || !drop_cap()) return false;
    (void)policy_close();
    if(g.policy.failed && !supervisor_stop_identity(g.policy.process_id,g.policy.thread_id))return false;
    g.terminal_cleanup_pending=false;
    if (framebuffer_output_valid()) terminal_set_render_enabled(true);
    return true;
}
#else
void polaris_native_begin_dp(const BootInfo *b,u32 p,u32 r){(void)b;(void)p;(void)r;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
bool polaris_native_restart(void){return false;}
bool polaris_native_launch(const BootInfo *boot){(void)boot;return false;}
bool polaris_native_reconnect(u64 old_output){(void)old_output;return false;}
void polaris_native_present(void){terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_background_diagnostic(u32 r,bool s){(void)r;(void)s;}
void polaris_native_background_policy_diagnostic(bool s){(void)s;}
bool polaris_native_can_diagnostic(u32 r){(void)r;return false;}
bool polaris_native_terminal(void){return true;}
void polaris_native_abort(void){}
void polaris_native_policy_diagnostic(bool spin){(void)spin;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
bool polaris_native_power_prepare(void) {return true;}
void polaris_native_poll(void) {}
void polaris_native_diagnostic(u32 role,bool spin) {(void)role;(void)spin;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_status(void) {terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_begin_vtotal(const BootInfo *boot,u32 prefix){(void)boot;(void)prefix;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_begin_rescue_fault(const BootInfo *boot,u32 prefix){(void)boot;(void)prefix;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_begin(const BootInfo *boot) {(void)boot;terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_rescue(void) {terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
void polaris_native_finish(void) {terminal_writeln("POLARIS NATIVE WRITES DISABLED IN THIS BUILD.");}
#endif
