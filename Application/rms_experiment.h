#ifndef RMS_EXPERIMENT_H
#define RMS_EXPERIMENT_H

unsigned rms_experiment_server_priority(void);

#include "tim2_dispatch.h"

void rms_experiment_init(void);
void rms_experiment_run(void);
/* Start the registered workers' release interface and prepare a shared source. */
bool rms_experiment_prepare_source(uint32_t epoch_us, Tim2EventSource *source);

#endif
