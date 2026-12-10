#ifndef SCHEDULER_BACKGROUND_H
#define SCHEDULER_BACKGROUND_H

#include "aperiodic_queue.h"
#include "FreeRTOS.h"

typedef struct
{
  AperiodicQueueStats counts;
  uint32_t executing_id;
  uint32_t executing_scheduled_cycles;
  uint32_t pending_ids[APERIODIC_PENDING_CAPACITY];
} BackgroundSnapshot;

/* Calibrate TASK_APERIODIC and create the one static worker before scheduler start. */
bool scheduler_background_init(void);
/* Offer a release and notify the worker on an empty-to-nonempty transition. */
bool scheduler_background_offer_from_isr(uint32_t id, uint32_t scheduled_us, uint32_t actual_us,
                                          uint32_t *pending, BaseType_t *higher_priority_woken);
void scheduler_background_snapshot_from_isr(BackgroundSnapshot *snapshot, uint32_t cutoff_cycles);
AperiodicQueueStats scheduler_background_stats(void);
uint32_t scheduler_background_iterations(void);
#ifdef REALTIME_PHASE8
void scheduler_background_stop_from_isr(void);
uint32_t scheduler_background_stack_words(void);
#endif

#endif
