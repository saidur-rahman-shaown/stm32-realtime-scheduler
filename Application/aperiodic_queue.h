#ifndef APERIODIC_QUEUE_H
#define APERIODIC_QUEUE_H

#include "experiment_config.h"

#include <stdbool.h>

typedef struct
{
  uint32_t id;
  uint32_t scheduled_us;
  uint32_t actual_us;
  uint32_t budget_us;
  uint32_t remaining_iterations;
  uint32_t first_dispatch_us;
  uint32_t completion_us;
#if defined(REALTIME_BACKGROUND_EXPERIMENT) || defined(REALTIME_SPORADIC_EXPERIMENT)
  uint8_t queue_occupancy_at_arrival;
#endif
} AperiodicJob;

typedef struct
{
  uint32_t offered;
  uint32_t admitted;
  uint32_t rejected;
  uint32_t pending;
  uint32_t peak_pending;
  uint32_t executing;
  uint32_t completed;
  uint32_t removed_for_test;
} AperiodicQueueStats;

typedef struct
{
  AperiodicJob pending[APERIODIC_PENDING_CAPACITY];
  AperiodicQueueStats stats;
  uint32_t executing_id;
  uint32_t read_index;
} AperiodicQueue;

typedef enum { APERIODIC_FOR_EXECUTION, APERIODIC_FOR_TEST } AperiodicDequeueMode;

void aperiodic_queue_init(AperiodicQueue *queue);
/* Single producer at the TIM2 interrupt priority. Job IDs must be nonzero. */
bool aperiodic_queue_enqueue_from_isr(AperiodicQueue *queue, const AperiodicJob *job, uint32_t *pending);
/* Task context. Supports at most one job in execution across dequeues. */
bool aperiodic_queue_dequeue(AperiodicQueue *queue, AperiodicJob *job, AperiodicDequeueMode mode);
bool aperiodic_queue_complete(AperiodicQueue *queue, uint32_t id);
bool aperiodic_queue_peek(const AperiodicQueue *queue, AperiodicJob *job);
/* Snapshot current occupancy, high-water mark, overflows and accounting. */
AperiodicQueueStats aperiodic_queue_stats(const AperiodicQueue *queue);

/* ISR snapshot serialized against the queue's task-side critical sections. */
AperiodicQueueStats aperiodic_queue_snapshot(const AperiodicQueue *queue, uint32_t *executing_id,
                                             uint32_t pending_ids[APERIODIC_PENDING_CAPACITY]);
bool aperiodic_queue_empty(const AperiodicQueue *queue);
bool aperiodic_queue_full(const AperiodicQueue *queue);
/* Call only after stopping the producer and all consumers. */
void aperiodic_queue_reset(AperiodicQueue *queue);

#endif
