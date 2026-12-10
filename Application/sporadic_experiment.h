#ifndef SPORADIC_EXPERIMENT_H
#define SPORADIC_EXPERIMENT_H

#include "tim2_dispatch.h"

bool sporadic_experiment_init(void);
Tim2EventSource sporadic_experiment_prepare(uint32_t epoch_us, uint32_t cutoff_us);
bool sporadic_experiment_drain_expired(uint32_t now_us);
void sporadic_experiment_report(char *line, size_t capacity, bool (*send)(const char *, unsigned));

#endif
