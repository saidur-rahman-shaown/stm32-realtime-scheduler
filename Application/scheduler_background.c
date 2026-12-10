#include "scheduler_background.h"

#include "cycle_counter.h"
#include "scheduler.h"
#include "scheduler_trace.h"
#include "workload.h"
#include "workload_calibration.h"

#include <stddef.h>

_Static_assert(RMS_LOWEST_WORKER_PRIORITY > BACKGROUND_WORKER_PRIORITY &&
               BACKGROUND_WORKER_PRIORITY > EXPERIMENT_REPORT_PRIORITY,
               "Periodic workers precede the background worker, then telemetry");

static AperiodicQueue queue;
static TaskRuntime worker;
static StaticTask_t tcb;
static StackType_t stack[BACKGROUND_STACK_WORDS];
#ifdef REALTIME_PHASE8
static volatile bool drain_stopped;
void scheduler_background_stop_from_isr(void) { drain_stopped = true; }
uint32_t scheduler_background_stack_words(void) { return uxTaskGetStackHighWaterMark(worker.handle); }
#endif

static void worker_main(void *argument)
{
  (void)argument;
  for (;;)
  {
    AperiodicJob job;
    taskENTER_CRITICAL();
    if (
#ifdef REALTIME_PHASE8
        drain_stopped ||
#endif
        !aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_EXECUTION))
    {
      taskEXIT_CRITICAL();
      /* A notification posted between the empty check and this call is retained. */
      (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }

    const JobRelease release = {
      .job_id = job.id, .scheduled_us = job.scheduled_us, .actual_us = job.actual_us,
      .queue_occupancy_at_arrival = job.queue_occupancy_at_arrival
    };
    metrics_release(&worker.job, TASK_APERIODIC, &release);
    scheduler_trace_begin_job(&worker);
    taskEXIT_CRITICAL();

#ifdef REALTIME_BACKGROUND_CHUNKED
    workload_run_chunked(job.remaining_iterations);
#else
    tasks_execute(job.remaining_iterations);
#endif

    taskENTER_CRITICAL();
    scheduler_trace_finish_job(&worker);
    const bool completed = aperiodic_queue_complete(&queue, job.id);
    configASSERT(completed);
    (void)completed;
    taskEXIT_CRITICAL();
  }
}

bool scheduler_background_init(void)
{
  worker.config = tasks_get_config(TASK_APERIODIC);
  if (worker.handle != NULL || worker.config == NULL || worker.config->type != TASK_EVENT_DRIVEN)
  {
    return false;
  }
#ifdef REALTIME_BACKGROUND_CHUNKED
  if (!workload_calibrate_chunked(worker.config->execution_budget_us, &worker.calibrated_iterations))
#else
  if (!workload_calibrate(worker.config->execution_budget_us, &worker.calibrated_iterations))
#endif
  {
    return false;
  }
  aperiodic_queue_init(&queue);
  worker.handle = xTaskCreateStatic(worker_main, worker.config->name, BACKGROUND_STACK_WORDS,
                                    NULL, BACKGROUND_WORKER_PRIORITY, stack, &tcb);
  if (worker.handle == NULL)
  {
    return false;
  }
  scheduler_trace_register_worker(&worker);
  return true;
}

bool scheduler_background_offer_from_isr(uint32_t id, uint32_t scheduled_us, uint32_t actual_us,
                                          uint32_t *pending, BaseType_t *higher_priority_woken)
{
  const AperiodicJob job = {
    .id = id, .scheduled_us = scheduled_us, .actual_us = actual_us,
    .budget_us = worker.config->execution_budget_us, .remaining_iterations = worker.calibrated_iterations
  };
  const bool admitted = aperiodic_queue_enqueue_from_isr(&queue, &job, pending);
  if (admitted && *pending == 1U)
  {
    vTaskNotifyGiveFromISR(worker.handle, higher_priority_woken);
  }
  return admitted;
}

void scheduler_background_snapshot_from_isr(BackgroundSnapshot *snapshot, uint32_t cutoff_cycles)
{
  snapshot->counts = aperiodic_queue_snapshot(&queue, &snapshot->executing_id, snapshot->pending_ids);
  snapshot->executing_scheduled_cycles = 0U;
  if (worker.job.active)
  {
    snapshot->executing_scheduled_cycles = worker.job.record.scheduled_cycles;
    if (worker.job.segment_open)
    {
      snapshot->executing_scheduled_cycles += cycle_counter_elapsed(worker.job.segment_start_cycles, cutoff_cycles);
    }
  }
}

AperiodicQueueStats scheduler_background_stats(void)
{
  return aperiodic_queue_stats(&queue);
}

uint32_t scheduler_background_iterations(void)
{
  return worker.calibrated_iterations;
}
