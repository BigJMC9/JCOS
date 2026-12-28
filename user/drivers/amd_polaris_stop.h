#ifndef JAOS_AMD_POLARIS_STOP_H
#define JAOS_AMD_POLARIS_STOP_H
#include "../../include/polaris_stop_plan.h"
/* Unlinked preparation module: CPU callback model only. Future physical
 * admission needs independent kernel gates and all outstanding witnesses.
 * A successful model run proves neither GPU drain nor reusable VRAM. */
#define POLARIS_STOP_MODEL_UPDATE POLARIS_STOP_FIELDS
#define POLARIS_STOP_MODEL_MAX_READS 372U
typedef struct PolarisStopModelState {
    const struct PolarisStopModelState *self;
    JcosU32 started,attempted_mask,confirmed_mask,reads,complete;
} PolarisStopModelState;
typedef struct {
    void *context;
    int (*admit)(void*);
    int (*read)(void*,JcosU32 pipe,JcosU32 field,JcosU32*);
    int (*write_zero)(void*,JcosU32 pipe);
} PolarisStopModelIo;
/* State must be zero and stay at its original address. Once entered, any
 * result consumes it. No retries, restoration or resume after a partial store.
 * attempted_mask includes a refused callback that may already have stored.
 * confirmed_mask means observed zero, never device completion. */
int polaris_stop_model_run(const PolarisStopPlan*,PolarisStopModelState*,const PolarisStopModelIo*);
#endif
