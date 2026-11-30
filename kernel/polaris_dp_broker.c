#include "polaris_driver.h"
#include "polaris_program_gate.h"
#include "ipc.h"
#include "timer.h"
#include "scheduler.h"
#include "interrupts.h"
#include "device_mmio.h"
#include "lib.h"
typedef struct {PolarisDriver *driver;u64 started;u32 frequency;} Conversation;
static bool current(const Conversation *c) {
    return c->driver->layout_ready && c->frequency && timer_initialized() && timer_frequency()==c->frequency &&
        timer_ticks()-c->started<(u64)c->frequency*2 &&
        managed_service_connection_current(&c->driver->service,&c->driver->connection) &&
        managed_service_process_id(&c->driver->service)==c->driver->process_id;
}
static u64 remaining(const Conversation *c) {
    if(!current(c))return 0;
    u64 elapsed=timer_ticks()-c->started,budget=(u64)c->frequency*2;
    return elapsed<budget?budget-elapsed:0;
}
static bool ready(const Conversation *c) {
    for(;;) {
        u64 flags;__asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
        interrupts_disable();
        bool valid=current(c),idle=valid && managed_service_idle(&c->driver->service);
        bool scheduled=idle || (valid && scheduler_yield());
        if(flags&(1ULL<<9))interrupts_enable();
        if(idle)return true;
        if(!scheduled)return false;
    }
}
bool polaris_driver_dp(PolarisDriver *d,const PolarisDpIo *io,u32 fault,PolarisDpResult *out){
 if(!out)return false;k_memset(out,0,sizeof(*out));
 if(!d || !d->layout_ready || !io || d->retained_only || d->dp_attempted || d->vtotal_attempted || fault>5 ||
  (d->role!=1 && d->role!=2) || (d->role==1?!d->program_attempted:d->program_attempted) ||
  !polaris_surface_runtime_valid(&d->runtime) || !d->process_id || !timer_initialized() || !timer_frequency() ||
  timer_frequency()>POLARIS_DP_MAX_TIMER_HZ || !device_mmio_interrupts_enabled() || !scheduler_preemption_enabled())return false;
 d->dp_attempted=true;
 PolarisDpGate gate;if(!polaris_dp_gate_init(&gate,d->runtime.profile,d->role==2))return false;
 Conversation c={d,timer_ticks(),timer_frequency()};IpcMessage q,r;k_memset(&q,0,sizeof(q));
 q.word_count=4;q.words[0]=POLARIS_NATIVE_HEADER(POLARIS_NATIVE_DP);q.words[1]=d->role;q.words[2]=fault;
 if(!current(&c) || !managed_service_send_oneway(&d->service,&d->connection,&q))return false;
 bool complete=false;
 for(u32 n=0;n<=POLARIS_DP_MESSAGES;++n){
  k_memset(&q,0,sizeof(q));u64 timeout=remaining(&c);
  if(!timeout || !ipc_receive_blocking_for(process_kernel(),d->connection.receive_handle,&q,timeout) ||
   !current(&c) || q.word_count!=4 || q.words[1]!=d->connection.incarnation)break;
  /* After the selected ACK even a noncooperative driver gets no more IO or
   * successful completion. Let the actual process execute its UD2. */
  if(fault && gate.result.write_attempts>=fault)break;
  if(q.words[0]==POLARIS_NATIVE_REPLY){
   complete=!fault && gate.result.complete && !gate.poisoned && q.words[2]==POLARIS_NATIVE_DP &&
    q.words[3]==gate.result.frame_delta && ready(&c);break;
  }
  u32 value=0;
  if(q.words[0]!=POLARIS_DP_REQUEST || !polaris_dp_gate_step(&gate,io,q.words[2],q.words[3],&value) || !current(&c))break;
  k_memset(&r,0,sizeof(r));r.word_count=4;r.words[0]=POLARIS_DP_RESPONSE;r.words[1]=d->connection.incarnation;r.words[2]=q.words[2];r.words[3]=value;
  timeout=remaining(&c);if(!timeout || !ipc_send_blocking_for(process_kernel(),d->connection.send_handle,&r,timeout))break;
 }
 *out=gate.result;return complete;
}
