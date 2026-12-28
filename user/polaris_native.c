#include "lib/syscall.h"
#include "drivers/amd_polaris_plane.h"
#include "drivers/amd_polaris_program.h"
#include "drivers/amd_polaris_vtotal.h"
#include "drivers/amd_polaris_dp.h"
#include "../include/program_startup.h"
#include "../include/polaris_native_protocol.h"
#include "drivers/scanout_render.h"
#ifndef POLARIS_NATIVE_ROLE
#define POLARIS_NATIVE_ROLE POLARIS_NATIVE_ROLE_PRIMARY
#endif
static void message_clear(JcosIpcMessage *m) {
    m->word_count=4; for (JcosU32 i=0;i<4;++i) m->words[i]=0;
}
typedef struct {JcosCapabilityHandle command,reply;JcosU64 incarnation;JcosU32 sequence;} BrokerClient;
static int exchange(void *context,JcosU32 operation,JcosU32 field,JcosU32 payload,JcosU32 *value) {
    BrokerClient *c=context;
    *value=0;
    if(c->sequence>=POLARIS_REBIND_MESSAGES)return 0;
    JcosU64 tag=POLARIS_REBIND_TAG(++c->sequence,operation,field);
    JcosIpcMessage q,r;message_clear(&q);message_clear(&r);
    q.words[0]=POLARIS_REBIND_REQUEST;q.words[1]=c->incarnation;q.words[2]=tag;q.words[3]=payload;
    if(!jcos_ipc_send_blocking(c->reply,&q) || !jcos_ipc_receive_blocking(c->command,&r) ||
       r.word_count!=4 || r.words[0]!=POLARIS_REBIND_RESPONSE || r.words[1]!=c->incarnation ||
       r.words[2]!=tag || r.words[3]>0xFFFFFFFFULL ||
       (operation!=POLARIS_REBIND_READ && r.words[3]))return 0;
    *value=(JcosU32)r.words[3];return 1;
}
typedef struct {BrokerClient client;JcosU32 fault_prefix,writes;} VtotalClient;
static int vtotal_exchange(void *context,JcosU32 operation,JcosU32 field,JcosU32 payload,JcosU32 *value){
 VtotalClient *v=context;BrokerClient *c=&v->client;*value=0;
 if(c->sequence>=POLARIS_VTOTAL_MESSAGES)return 0;
 JcosU64 tag=POLARIS_VTOTAL_TAG(++c->sequence,operation,field);JcosIpcMessage q,r;message_clear(&q);message_clear(&r);
 q.words[0]=POLARIS_VTOTAL_REQUEST;q.words[1]=c->incarnation;q.words[2]=tag;q.words[3]=payload;
 if(!jcos_ipc_send_blocking(c->reply,&q) || !jcos_ipc_receive_blocking(c->command,&r) ||
  r.word_count!=4 || r.words[0]!=POLARIS_VTOTAL_RESPONSE || r.words[1]!=c->incarnation || r.words[2]!=tag ||
  r.words[3]>0xFFFFFFFFULL || (operation!=POLARIS_VTOTAL_READ && r.words[3]))return 0;
 if(operation==POLARIS_VTOTAL_WRITE && ++v->writes==v->fault_prefix){__asm__ volatile("ud2");__builtin_unreachable();}
 *value=(JcosU32)r.words[3];return 1;
}
typedef struct {BrokerClient client;JcosU32 fault_prefix,writes;} DpClient;
static int dp_exchange(void *context,JcosU32 operation,JcosU32 field,JcosU32 payload,JcosU32 *value){
 DpClient *v=context;BrokerClient *c=&v->client;*value=0;
 if(c->sequence>=POLARIS_DP_MESSAGES)return 0;
 JcosU64 tag=POLARIS_DP_TAG(++c->sequence,operation,field);JcosIpcMessage q,r;message_clear(&q);message_clear(&r);
 q.words[0]=POLARIS_DP_REQUEST;q.words[1]=c->incarnation;q.words[2]=tag;q.words[3]=payload;
 if(!jcos_ipc_send_blocking(c->reply,&q) || !jcos_ipc_receive_blocking(c->command,&r) ||
  r.word_count!=4 || r.words[0]!=POLARIS_DP_RESPONSE || r.words[1]!=c->incarnation || r.words[2]!=tag ||
  r.words[3]>0xFFFFFFFFULL || (operation!=POLARIS_DP_READ && r.words[3]))return 0;
 if(operation==POLARIS_DP_WRITE && ++v->writes==v->fault_prefix){__asm__ volatile("ud2");__builtin_unreachable();}
 *value=(JcosU32)r.words[3];return 1;
}
__attribute__((noreturn))
void jcos_main(const JcosProgramStartup *s) {
    if (!s || s->magic!=JCOS_PROGRAM_STARTUP_MAGIC || s->version!=1 || s->size!=sizeof(*s) ||
        s->flags || s->environment_count || s->capability_count!=2 || s->argument_count!=3 ||
        !s->arguments[0] || s->arguments[1]!=POLARIS_NATIVE_FB_VA ||
        !s->arguments[2] || (s->arguments[2]&255ULL) || s->arguments[2]>=(1ULL<<40) || !s->capabilities[0] || !s->capabilities[1]) jcos_thread_exit();
    PolarisDisplayObservation observation;
    observation.surface_gpu_address=s->arguments[2];
    observation.depth=2;observation.format=0;observation.array_mode=1;observation.restrictions=0;
    JcosScanoutLayout layout;int layout_attempted=0,layout_ready=0;
    PolarisPlaneWitness witness; JcosU64 identity=0; JcosU32 next_step=0; int drawn=0,attempted=0,programmed=0,vertical_attempted=0,vertical_done=0,dp_attempted=0,dp_done=0;
    for (;;) {
        JcosIpcMessage q,r; message_clear(&q); message_clear(&r);
        if (!jcos_ipc_receive_blocking(s->capabilities[0],&q)) jcos_thread_exit();
        r.words[0]=POLARIS_NATIVE_REPLY; r.words[1]=s->arguments[0];
        if (q.word_count!=4 || (q.words[0]>>32)!=POLARIS_NATIVE_VERSION) jcos_thread_exit();
        JcosU32 op=(JcosU32)q.words[0];
        if (op==POLARIS_NATIVE_PING && !q.words[2] && !q.words[3]) {
            r.words[2]=POLARIS_NATIVE_ROLE;r.words[3]=q.words[1];
        } else if(op==POLARIS_NATIVE_LAYOUT && !layout_attempted && !identity && !attempted && !drawn) {
            layout_attempted=1;
            layout_ready=jcos_scanout_layout_decode(q.words[1],q.words[2],q.words[3],&layout) &&
                layout.backing_bytes<=(1ULL<<40)-observation.surface_gpu_address;
            if(layout_ready) {
                observation.linear_span_bytes=layout.backing_bytes;
                observation.surface_width=layout.width;observation.surface_height=layout.height;
                observation.pitch_pixels=layout.stride_pixels;
                r.words[2]=POLARIS_NATIVE_LAYOUT;r.words[3]=layout.required_bytes;
            }
        } else if (op==POLARIS_NATIVE_RETAINED && layout_ready && POLARIS_NATIVE_ROLE==POLARIS_NATIVE_ROLE_PRIMARY &&
                   !identity && !attempted && !drawn && q.words[1] && !q.words[2] && !q.words[3]) {
            identity=q.words[1];attempted=1; /* No CONFIG/STEP/EXECUTE/DRAW in this entry. */
            r.words[2]=POLARIS_NATIVE_RETAINED;r.words[3]=identity;
        } else if (op==POLARIS_NATIVE_CONFIG && layout_ready && !identity && q.words[1] && !drawn) {
            identity=q.words[1];
            witness.values[0][0]=witness.values[1][0]=0;
            witness.values[0][1]=witness.values[1][1]=(JcosU32)q.words[3];
            witness.values[0][2]=(JcosU32)q.words[2]; witness.values[1][2]=(JcosU32)(q.words[2]>>32);
            if (q.words[3]>0xFFFFFFFFULL) identity=0;
            JcosU64 tag; JcosU32 value;
            if (!polaris_plane_recipe_target_step(&observation,&witness,0,0,&tag,&value)) identity=0;
            r.words[2]=identity;
        } else if (op==POLARIS_NATIVE_STEP && layout_ready && identity && q.words[1]==identity && q.words[2]==next_step && next_step<5 && !attempted && !q.words[3]) {
            JcosU64 tag; JcosU32 value;
            if (polaris_plane_recipe_target_step(&observation,&witness,0,(JcosU32)q.words[2],&tag,&value)) {
                r.words[2]=tag; r.words[3]=value;++next_step;
            }
        } else if ((op==POLARIS_NATIVE_EXECUTE || op==POLARIS_NATIVE_SWITCH) && layout_ready && identity && q.words[1]==identity &&
                   next_step==5 && !attempted && !drawn && !q.words[3] &&
                   (op==POLARIS_NATIVE_EXECUTE ? !q.words[2] :
                    q.words[2] && !(q.words[2]&255ULL) && q.words[2]<(1ULL<<40) && q.words[2]!=observation.surface_gpu_address)) {
            attempted=1;
            BrokerClient client={s->capabilities[0],s->capabilities[1],s->arguments[0],0};
            PolarisUserProgramIo io={&client,exchange};JcosU32 delta=0;
            JcosU64 current=op==POLARIS_NATIVE_SWITCH?q.words[2]:observation.surface_gpu_address;
            programmed=op==POLARIS_NATIVE_SWITCH?
                polaris_user_program_switch(&io,current,observation.surface_gpu_address,witness.values[0][POLARIS_WITNESS_FLIP_CONTROL],&delta):
                polaris_user_program_target(&io,current,witness.values[0][POLARIS_WITNESS_FLIP_CONTROL],&delta);
            if(!programmed)jcos_thread_exit();
            r.words[2]=op;r.words[3]=delta;
        } else if((op==POLARIS_NATIVE_VTOTAL || op==POLARIS_NATIVE_RESCUE_VTOTAL_FAULT) &&
                  layout_ready && !vertical_attempted && !dp_attempted && !drawn && q.words[1]==POLARIS_NATIVE_ROLE &&
                  q.words[2]<=3 && !q.words[3] &&
                  (op==POLARIS_NATIVE_RESCUE_VTOTAL_FAULT ?
                    POLARIS_NATIVE_ROLE==POLARIS_NATIVE_ROLE_RESCUE && q.words[2] && !identity && !attempted :
                    (POLARIS_NATIVE_ROLE==1 ? identity && programmed : !identity && !attempted && !q.words[2]))){
            vertical_attempted=1;
            VtotalClient client={{s->capabilities[0],s->capabilities[1],s->arguments[0],0},(JcosU32)q.words[2],0};
            PolarisUserVtotalIo io={&client,vtotal_exchange};JcosU32 delta=0;
            vertical_done=polaris_user_vtotal(&io,POLARIS_NATIVE_ROLE==2,&delta);
            if(!vertical_done || op==POLARIS_NATIVE_RESCUE_VTOTAL_FAULT)jcos_thread_exit();r.words[2]=POLARIS_NATIVE_VTOTAL;r.words[3]=delta;
        } else if(op==POLARIS_NATIVE_DP && layout_ready && !dp_attempted && !vertical_attempted && !drawn &&
                  q.words[1]==POLARIS_NATIVE_ROLE && q.words[2]<=5 && !q.words[3] &&
                  (POLARIS_NATIVE_ROLE==1 ? identity && programmed : !identity && !attempted)){
            dp_attempted=1;
            DpClient client={{s->capabilities[0],s->capabilities[1],s->arguments[0],0},(JcosU32)q.words[2],0};
            PolarisUserDpIo io={&client,dp_exchange};JcosU32 delta=0;
            dp_done=polaris_user_dp(&io,POLARIS_NATIVE_ROLE==2,&delta);
            if(!dp_done || q.words[2])jcos_thread_exit();
            r.words[2]=POLARIS_NATIVE_DP;r.words[3]=delta;
        } else if (op==POLARIS_NATIVE_DRAW && layout_ready && identity && programmed && !drawn && q.words[1]==POLARIS_NATIVE_ROLE && !q.words[2] && !q.words[3]) {
            if(!jcos_scanout_diagnostic((volatile JcosU32 *)s->arguments[1],&layout,POLARIS_NATIVE_ROLE,
                vertical_done,dp_done))jcos_thread_exit();
            drawn=1;r.words[2]=POLARIS_NATIVE_ROLE;
        } else if ((op==POLARIS_NATIVE_TEST_FAULT || op==POLARIS_NATIVE_TEST_SPIN) &&
                   q.words[1]==POLARIS_NATIVE_ROLE && !q.words[2] && !q.words[3]) {
            /* Acknowledge this exact branch before leaving the command loop.
             * No second reply or new ordinary request can follow the ACK. */
            r.words[2]=op;r.words[3]=POLARIS_NATIVE_ROLE;
            if (!jcos_ipc_send_blocking(s->capabilities[1],&r)) jcos_thread_exit();
            if (op==POLARIS_NATIVE_TEST_FAULT) {__asm__ volatile ("ud2");__builtin_unreachable();}
            for (;;) __asm__ volatile ("pause" : : : "memory");
        } else if (op==POLARIS_NATIVE_FAULT && POLARIS_NATIVE_ROLE==POLARIS_NATIVE_ROLE_PRIMARY) {
            __asm__ volatile ("ud2"); __builtin_unreachable();
        } else if (op==POLARIS_NATIVE_SPIN && POLARIS_NATIVE_ROLE==POLARIS_NATIVE_ROLE_PRIMARY) {
            for (;;) __asm__ volatile ("pause");
        } else if (op==POLARIS_NATIVE_STOP && !q.words[1] && !q.words[2] && !q.words[3]) {
            if (!jcos_ipc_send_blocking(s->capabilities[1],&r)) jcos_thread_exit();
            jcos_thread_exit();
        }
        if (!jcos_ipc_send_blocking(s->capabilities[1],&r)) jcos_thread_exit();
    }
}
