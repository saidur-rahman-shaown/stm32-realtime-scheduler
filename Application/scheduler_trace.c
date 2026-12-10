#include "scheduler_trace.h"

#include "cycle_counter.h"
#include "scheduler.h"
#include "timebase.h"
#include "trace.h"
#ifdef REALTIME_SPORADIC_EXPERIMENT
#include "sporadic_runtime.h"
#endif

#include <stddef.h>

static TaskRuntime *selected_worker;
static TaskRuntime *queue_worker;
static TaskRuntime *unfinished_worker;
static const void *outgoing_task;
static bool trace_high;

void scheduler_trace_register_worker(TaskRuntime *worker)
{
  queue_worker = worker;
}

static void start_segment(TaskRuntime *worker, bool changed_task)
{
  trace_set(worker->config->trace_channel);
  metrics_switch_in(&worker->job, cycle_counter_now(), changed_task);
  trace_high = true;
}

void scheduler_trace_begin_job(TaskRuntime *worker)
{
  start_segment(worker, true);
}

void scheduler_trace_finish_job(TaskRuntime *worker)
{
  const uint32_t end_us = time_now_us();
  metrics_complete(&worker->job, end_us, cycle_counter_now());
  trace_reset(worker->config->trace_channel);
  trace_high = false;
}

void scheduler_trace_switched_out(const void *task)
{
#ifdef REALTIME_SPORADIC_EXPERIMENT
  sporadic_runtime_switched_out(task);
#endif
  outgoing_task = task;
  unfinished_worker = NULL;
  if (selected_worker == NULL)
  {
    return;
  }

  selected_worker->selected = false;
  if (trace_high)
  {
    metrics_switch_out(&selected_worker->job, cycle_counter_now());
    trace_reset(selected_worker->config->trace_channel);
    if (selected_worker->job.active)
    {
      unfinished_worker = selected_worker;
    }
    trace_high = false;
  }
  selected_worker = NULL;
}

void scheduler_trace_switched_in(const void *task)
{
#ifdef REALTIME_SPORADIC_EXPERIMENT
  sporadic_runtime_switched_in(task);
#endif
  const bool changed_task = outgoing_task != task;
  /* FreeRTOS may run both hooks and select the same task again. */
  if (unfinished_worker != NULL && changed_task)
  {
    metrics_preempt(&unfinished_worker->job);
  }
  unfinished_worker = NULL;

  selected_worker = queue_worker != NULL && queue_worker->handle == task ? queue_worker : scheduler_find_worker(task);
  if (selected_worker == NULL)
  {
    return;
  }

  selected_worker->selected = true;
  if (selected_worker->job.active)
  {
    start_segment(selected_worker, changed_task);
  }
}
