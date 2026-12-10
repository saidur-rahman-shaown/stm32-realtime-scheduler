#include "rms_experiment.h"

#include "experiment_config.h"
#include "mixed_config.h"
#include "periodic_release.h"
#include "periodic_telemetry.h"
#include "scheduler.h"
#include "scheduler_rms.h"
#ifdef REALTIME_SPORADIC_EXPERIMENT
#include "scheduler_sporadic.h"
#endif
#include "usart.h"

#include <stdio.h>
#include <string.h>

enum { RMS_START_LEAD_US = 5000 };

_Static_assert(RMS_LOWEST_WORKER_PRIORITY > EXPERIMENT_REPORT_PRIORITY &&
               RMS_LOWEST_WORKER_PRIORITY + SCHEDULER_MAX_WORKERS <= configMAX_PRIORITIES,
               "The periodic priority range must fit above the reporter");

static const TaskConfig *periodic_tasks[SCHEDULER_MAX_WORKERS];
static size_t task_count;
static bool ready;
#if defined(REALTIME_PHASE8) && defined(REALTIME_SPORADIC_EXPERIMENT)
static unsigned server_priority;
unsigned rms_experiment_server_priority(void) { return ready ? server_priority : 0U; }
#endif

static void report(const char *text)
{
  (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text, (uint16_t)strlen(text), 50U);
}

static void report_analysis(const TaskConfig *const ranked[], size_t count, const unsigned priorities[])
{
  static char line[112];
  const double utilization = rms_utilization(ranked, count);
  const unsigned long bound = (unsigned long)(rms_utilization_bound(count) * 1000000.0 + 0.5);
  const unsigned long whole = (unsigned long)utilization;
  const unsigned long fraction = (unsigned long)((utilization - (double)whole) * 1000000.0 + 0.5);
  (void)snprintf(line, sizeof line, "RMS nominal utilization %lu.%06lu, LL bound %lu.%06lu\r\n",
                 whole + fraction / 1000000UL, fraction % 1000000UL,
                 bound / 1000000UL, bound % 1000000UL);
  report(line);
  report("task,priority,budget_us,period_us,deadline_us,response_bound_us,status\r\n");
  for (size_t i = 0; i < count; ++i)
  {
    const TaskConfig *task = ranked[i];
    uint32_t response_us = 0;
    const RmsResponseStatus status = rms_response_time_us(ranked, i, &response_us);
    const char *label = "inconclusive";
    if (status == RMS_RESPONSE_WITHIN_DEADLINE)
    {
      label = "within_deadline";
    }
    else if (status == RMS_RESPONSE_EXCEEDS_DEADLINE)
    {
      label = "exceeds_deadline";
    }
    (void)snprintf(line, sizeof line, "%u,%u,%lu,%lu,%lu,%lu,%s\r\n",
                   (unsigned)task->id + 1U, priorities[i],
                   (unsigned long)task->execution_budget_us, (unsigned long)task->period_us,
                   (unsigned long)task->relative_deadline_us, (unsigned long)response_us, label);
    report(line);
  }
}

void rms_experiment_init(void)
{
  for (size_t id = 0; id < TASK_COUNT; ++id)
  {
    const TaskConfig *task = tasks_get_config((TaskId)id);
    if (task == NULL || task->type != TASK_PERIODIC)
    {
      continue;
    }
    if (task_count == SCHEDULER_MAX_WORKERS)
    {
      report("RMS setup failed: worker capacity exceeded.\r\n");
      return;
    }
    periodic_tasks[task_count++] = task;
  }

  unsigned priorities[SCHEDULER_MAX_WORKERS + 1U];
  if (!rms_assign_priorities(periodic_tasks, task_count, RMS_LOWEST_WORKER_PRIORITY, priorities) ||
      !scheduler_init())
  {
    report("RMS setup failed: task definitions or calibrator.\r\n");
    return;
  }
  const TaskConfig *const *ranked = periodic_tasks;
  size_t count = task_count;
#ifdef REALTIME_SPORADIC_EXPERIMENT
  const TaskConfig reservation = {
    .id = TASK_APERIODIC, .type = TASK_PERIODIC,
#ifdef REALTIME_PHASE8
    .execution_budget_us = MIXED_SERVER_BUDGET_US,
#else
    .execution_budget_us = REALTIME_SPORADIC_BUDGET_US,
#endif
    .period_us = MIXED_SERVER_PERIOD_US, .relative_deadline_us = MIXED_SERVER_PERIOD_US
  };
  const TaskConfig *with_server[SCHEDULER_MAX_WORKERS + 1U];
  for (size_t i = 0; i < task_count; ++i)
  {
    with_server[i] = periodic_tasks[i];
  }
  with_server[count++] = &reservation;
  if (!rms_assign_priorities(with_server, count, RMS_LOWEST_WORKER_PRIORITY, priorities))
  {
    report("Sporadic setup failed: server priority assignment.\r\n");
    return;
  }
  ranked = with_server;
#endif
  for (size_t i = 0; i < count; ++i)
  {
#ifdef REALTIME_SPORADIC_EXPERIMENT
    if (ranked[i]->id == TASK_APERIODIC)
    {
#ifdef REALTIME_PHASE8
      server_priority = priorities[i];
#else
      if (priorities[i] != SPORADIC_WORKER_PRIORITY)
      {
        report("Sporadic setup failed: the baseline requires one task above the server.\r\n");
        return;
      }
#endif
      continue;
    }
#endif
    if (!scheduler_register_task(ranked[i]->id, priorities[i]))
    {
      report("RMS setup failed: worker registration or calibration.\r\n");
      return;
    }
  }
  report_analysis(ranked, count, priorities);
  ready = true;
}

bool rms_experiment_prepare_source(uint32_t epoch_us, Tim2EventSource *source)
{
  return ready && scheduler_start() && periodic_release_prepare(periodic_tasks, task_count, epoch_us, source);
}

void rms_experiment_run(void)
{
  vTaskPrioritySet(NULL, EXPERIMENT_REPORT_PRIORITY);
  if (ready && scheduler_start() && periodic_telemetry_init() &&
      periodic_release_start(periodic_tasks, task_count, RMS_START_LEAD_US))
  {
    periodic_telemetry_run();
  }
  report("RMS experiment stopped: startup failed.\r\n");
  for (;;)
  {
    vTaskSuspend(NULL);
  }
}
