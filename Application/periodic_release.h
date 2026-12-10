#ifndef PERIODIC_RELEASE_H
#define PERIODIC_RELEASE_H

#include "tasks.h"
#include "tim2_dispatch.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
  uint32_t stale_drops;
  uint32_t active_overruns;
  uint32_t unavailable_drops;
  uint32_t deadline_misses;
} PeriodicReleaseStats;

/* Start the absolute schedule for previously registered periodic workers.
 * Call once, from a task after scheduler_start(). lead_us is measured before
 * adding each definition's initial offset. Priorities are assigned separately. */
bool periodic_release_start(const TaskConfig *const tasks[], size_t count, uint32_t lead_us);

/* Prepare the periodic source for a shared dispatcher. Epoch is a future TIM2 count. */
bool periodic_release_prepare(const TaskConfig *const tasks[], size_t count, uint32_t epoch_us,
                              Tim2EventSource *source);
/* Stop new releases while retaining active-job deadline monitoring. */
void periodic_release_close(void);
/* Set the admission cutoff before starting the dispatcher. */
void periodic_release_set_cutoff(uint32_t cutoff_us);
/* Close from the cutoff ISR and count in-window slots that were never offered. */
uint32_t periodic_release_close_at_from_isr(uint32_t cutoff_us);

/* Snapshot counters from task context. The three drop categories are disjoint. */
PeriodicReleaseStats periodic_release_stats(void);

#endif
