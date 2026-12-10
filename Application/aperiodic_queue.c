#include "aperiodic_queue.h"

#include "FreeRTOS.h"
#include "task.h"

void aperiodic_queue_init(AperiodicQueue *queue)
{
  queue->stats = (AperiodicQueueStats){0};
  queue->executing_id = 0U;
  queue->read_index = 0U;
}

bool aperiodic_queue_enqueue_from_isr(AperiodicQueue *queue, const AperiodicJob *job, uint32_t *pending)
{
  AperiodicQueueStats *stats = &queue->stats;
  ++stats->offered;
  const bool admitted = stats->pending < APERIODIC_PENDING_CAPACITY;
  if (admitted)
  {
    const uint32_t tail = (queue->read_index + stats->pending) % APERIODIC_PENDING_CAPACITY;
    queue->pending[tail] = *job;
    ++stats->admitted;
    ++stats->pending;
#if defined(REALTIME_BACKGROUND_EXPERIMENT) || defined(REALTIME_SPORADIC_EXPERIMENT)
    queue->pending[tail].queue_occupancy_at_arrival = (uint8_t)stats->pending;
#endif
    if (stats->pending > stats->peak_pending)
    {
      stats->peak_pending = stats->pending;
    }
  }
  else
  {
    ++stats->rejected;
  }
  *pending = stats->pending;
  return admitted;
}

bool aperiodic_queue_dequeue(AperiodicQueue *queue, AperiodicJob *job, AperiodicDequeueMode mode)
{
  taskENTER_CRITICAL();
  AperiodicQueueStats *stats = &queue->stats;
  const bool available = stats->pending != 0U &&
                         (mode == APERIODIC_FOR_TEST || stats->executing == 0U);
  if (available)
  {
    *job = queue->pending[queue->read_index];
    queue->read_index = (queue->read_index + 1U) % APERIODIC_PENDING_CAPACITY;
    --stats->pending;
    if (mode == APERIODIC_FOR_TEST)
    {
      ++stats->removed_for_test;
    }
    else
    {
      stats->executing = 1U;
      queue->executing_id = job->id;
    }
  }
  taskEXIT_CRITICAL();
  return available;
}

bool aperiodic_queue_complete(AperiodicQueue *queue, uint32_t id)
{
  taskENTER_CRITICAL();
  const bool matches = queue->stats.executing != 0U && queue->executing_id == id;
  if (matches)
  {
    queue->stats.executing = 0U;
    queue->executing_id = 0U;
    ++queue->stats.completed;
  }
  taskEXIT_CRITICAL();
  return matches;
}

bool aperiodic_queue_peek(const AperiodicQueue *queue, AperiodicJob *job)
{
  taskENTER_CRITICAL();
  const bool available = queue->stats.pending != 0U;
  if (available)
  {
    *job = queue->pending[queue->read_index];
  }
  taskEXIT_CRITICAL();
  return available;
}

AperiodicQueueStats aperiodic_queue_stats(const AperiodicQueue *queue)
{
  taskENTER_CRITICAL();
  const AperiodicQueueStats stats = queue->stats;
  taskEXIT_CRITICAL();
  return stats;
}

AperiodicQueueStats aperiodic_queue_snapshot(const AperiodicQueue *queue, uint32_t *executing_id,
                                             uint32_t pending_ids[APERIODIC_PENDING_CAPACITY])
{
  *executing_id = queue->executing_id;
  for (uint32_t i = 0; i < queue->stats.pending; ++i)
  {
    pending_ids[i] = queue->pending[(queue->read_index + i) % APERIODIC_PENDING_CAPACITY].id;
  }
  return queue->stats;
}

bool aperiodic_queue_empty(const AperiodicQueue *queue)
{
  return aperiodic_queue_stats(queue).pending == 0U;
}

bool aperiodic_queue_full(const AperiodicQueue *queue)
{
  return aperiodic_queue_stats(queue).pending == APERIODIC_PENDING_CAPACITY;
}

void aperiodic_queue_reset(AperiodicQueue *queue)
{
  aperiodic_queue_init(queue);
}
