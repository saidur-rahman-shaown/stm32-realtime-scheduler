#include "scheduler.h"

#include "cycle_counter.h"
#include "experiment_config.h"
#include "timebase.h"
#include "workload_calibration.h"

#include <stddef.h>

static TaskRuntime workers[SCHEDULER_MAX_WORKERS];
static StaticTask_t worker_tcb[SCHEDULER_MAX_WORKERS];
static StackType_t worker_stack[SCHEDULER_MAX_WORKERS][SCHEDULER_STACK_WORDS];
static size_t worker_count;
static bool initialized;
static bool started;

static TaskRuntime *find_task(TaskId id)
{
  for (size_t i = 0; i < worker_count; ++i)
  {
    if (workers[i].config->id == id)
    {
      return &workers[i];
    }
  }
  return NULL;
}

static void worker_main(void *argument)
{
  TaskRuntime *worker = argument;
  for (;;)
  {
    if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) == 0U)
    {
      continue;
    }
    tasks_execute(worker->calibrated_iterations);

    taskENTER_CRITICAL();
    const uint32_t completion_us = time_now_us();
    metrics_complete(&worker->job, completion_us, cycle_counter_now());
    taskEXIT_CRITICAL();
  }
}

bool scheduler_init(void)
{
  initialized = workload_calibration_init();
  return initialized;
}

bool scheduler_register_task(TaskId id, UBaseType_t priority)
{
  const TaskConfig *config = tasks_get_config(id);
  if (!initialized || started || config == NULL || priority >= configMAX_PRIORITIES ||
      worker_count == SCHEDULER_MAX_WORKERS || find_task(id) != NULL)
  {
    return false;
  }

  TaskRuntime *worker = &workers[worker_count];
  worker->config = config;
  if (!workload_calibrate(config->execution_budget_us, &worker->calibrated_iterations))
  {
    return false;
  }

  worker->handle = xTaskCreateStatic(worker_main, config->name, SCHEDULER_STACK_WORDS,
                                    worker, priority, worker_stack[worker_count],
                                    &worker_tcb[worker_count]);
  if (worker->handle == NULL)
  {
    return false;
  }

  ++worker_count;
  return true;
}

bool scheduler_start(void)
{
  if (!initialized || started || worker_count == 0U ||
      xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)
  {
    return false;
  }
  started = true;
  return true;
}

const TaskRuntime *scheduler_get_runtime(TaskId id)
{
  return find_task(id);
}

TaskRuntime *scheduler_find_worker(const void *handle)
{
  for (size_t i = 0; i < worker_count; ++i)
  {
    if (workers[i].handle == handle)
    {
      return &workers[i];
    }
  }
  return NULL;
}

SchedulerReleaseResult scheduler_release_from_isr(TaskId id, const JobRelease *release,
                                                  BaseType_t *higher_priority_woken)
{
  TaskRuntime *worker = find_task(id);
  if (!started || worker == NULL)
  {
    return SCHEDULER_RELEASE_UNAVAILABLE;
  }
  if (worker->job.active)
  {
    return SCHEDULER_RELEASE_ACTIVE;
  }
  /* A worker can still be returning to its wait after completing a job. Accept
   * only when FreeRTOS has switched it out, so each job gets a switch-in. */
  if (worker->selected)
  {
    return SCHEDULER_RELEASE_UNAVAILABLE;
  }

  metrics_release(&worker->job, id, release);
  vTaskNotifyGiveFromISR(worker->handle, higher_priority_woken);
  return SCHEDULER_RELEASE_ACCEPTED;
}

bool scheduler_check_deadline_from_isr(TaskId id, uint32_t now, uint32_t *alarm_us)
{
  TaskRuntime *worker = find_task(id);
  return worker != NULL && metrics_check_deadline(&worker->job, now, alarm_us);
}

bool scheduler_has_active_jobs(void)
{
  bool active = false;
  taskENTER_CRITICAL();
  for (size_t i = 0; i < worker_count; ++i)
  {
    active |= workers[i].job.active;
  }
  taskEXIT_CRITICAL();
  return active;
}
