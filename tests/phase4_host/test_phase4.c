#include "cycle_counter.h"
#include "experiment_config.h"
#include "periodic_release.h"
#include "scheduler.h"
#include "scheduler_rms.h"
#include "timebase.h"
#include "tim2_alarm.h"
#include "workload_calibration.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static const TaskConfig baseline[] = {
  {TASK_1, "Task1", TASK_PERIODIC, 1000, 10000, 10000, 0, TRACE_TASK1},
  {TASK_2, "Task2", TASK_PERIODIC, 3000, 20000, 20000, 0, TRACE_TASK2},
  {TASK_3, "Task3", TASK_PERIODIC, 5000, 50000, 50000, 0, TRACE_TASK3}
};

static const TaskConfig simulated[] = {
  {TASK_1, "Task1", TASK_PERIODIC, 3, 20, 20, 0, TRACE_TASK1},
  {TASK_2, "Task2", TASK_PERIODIC, 6, 40, 40, 0, TRACE_TASK2},
  {TASK_3, "Task3", TASK_PERIODIC, 9, 50, 50, 7, TRACE_TASK3}
};

static uint32_t now, armed;
static unsigned notifications, yields, reads_at_yield, arrival_pulses;
static bool deadline_high;

void TIM2_IRQHandler(void);

const TaskConfig *tasks_get_config(TaskId id) { return &simulated[id]; }
void tasks_execute(uint32_t iterations) { (void)iterations; assert(false); }
uint32_t time_now_us(void) { return now; }
uint32_t cycle_counter_now(void) { return now * 180U; }
uint32_t cycle_counter_elapsed(uint32_t start, uint32_t end) { return end - start; }
bool workload_calibration_init(void) { return true; }
bool workload_calibrate(uint32_t budget, uint32_t *iterations) { *iterations = budget; return true; }
void tim2_alarm_start(uint32_t timestamp) { armed = timestamp; }
void tim2_alarm_arm(uint32_t timestamp) { armed = timestamp; }
void tim2_alarm_acknowledge(void) {}
void tim2_alarm_stop(void) {}
void tim2_alarm_pend(void) {}
int xTaskGetSchedulerState(void) { return taskSCHEDULER_RUNNING; }

void trace_set(TraceChannel channel)
{
  if (channel == TRACE_ARRIVAL)
  {
    ++arrival_pulses;
  }
  else if (channel == TRACE_DEADLINE)
  {
    deadline_high = true;
  }
}

void trace_reset(TraceChannel channel)
{
  if (channel == TRACE_DEADLINE)
  {
    deadline_high = false;
  }
}

TaskHandle_t xTaskCreateStatic(void (*entry)(void *), const char *name, uint32_t depth,
                               void *argument, UBaseType_t priority, StackType_t *stack,
                               StaticTask_t *tcb)
{
  assert(entry && name && depth == 192 && argument && stack && tcb);
  tcb->priority = priority;
  return tcb;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, uint32_t timeout)
{
  (void)clear;
  (void)timeout;
  assert(false);
  return 0;
}

void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken)
{
  assert(task);
  ++notifications;
  *woken = pdTRUE;
}

void test_yield_from_isr(BaseType_t woken)
{
  reads_at_yield = notifications;
  yields += woken == pdTRUE;
}

static void check_analysis(void)
{
  const TaskConfig *tasks[] = { &baseline[2], &baseline[0], &baseline[1] };
  unsigned priorities[3];
  assert(rms_assign_priorities(tasks, 3, 8, priorities));
  assert(tasks[0]->id == TASK_1 && tasks[1]->id == TASK_2 && tasks[2]->id == TASK_3);
  assert(priorities[0] == 10 && priorities[1] == 9 && priorities[2] == 8);
  assert(fabs(rms_utilization(tasks, 3) - 0.35) < 1e-9);
  assert(fabs(rms_utilization_bound(3) - 0.7797631497) < 1e-9);
  const uint32_t expected[] = {1000, 4000, 9000};
  for (size_t i = 0; i < 3; ++i)
  {
    uint32_t response;
    assert(rms_response_time_us(tasks, i, &response) == RMS_RESPONSE_WITHIN_DEADLINE);
    assert(response == expected[i]);
  }

  TaskConfig tie = baseline[1];
  tie.period_us = 10000;
  tie.relative_deadline_us = 10000;
  const TaskConfig *pair[] = { &tie, &baseline[0] };
  assert(rms_assign_priorities(pair, 2, 8, priorities));
  assert(pair[0]->id == TASK_1 && pair[1]->id == TASK_2);

  tie.execution_budget_us = 9000;
  uint32_t response;
  assert(rms_utilization(pair, 2) > rms_utilization_bound(2));
  assert(rms_response_time_us(pair, 1, &response) == RMS_RESPONSE_WITHIN_DEADLINE);
  assert(response == 10000);
  tie.execution_budget_us = 9001;
  assert(rms_response_time_us(pair, 1, &response) == RMS_RESPONSE_EXCEEDS_DEADLINE);
  tie.relative_deadline_us = 10001;
  assert(rms_response_time_us(pair, 1, &response) == RMS_RESPONSE_INCONCLUSIVE);

  const TaskConfig frequent = { .period_us = 5, .execution_budget_us = 2 };
  const TaskConfig infrequent = { .period_us = 15, .relative_deadline_us = 15,
                                  .execution_budget_us = 4 };
  pair[0] = &frequent;
  pair[1] = &infrequent;
  assert(rms_response_time_us(pair, 1, &response) == RMS_RESPONSE_WITHIN_DEADLINE);
  assert(response == 8);

  TaskConfig long_job = baseline[2];
  TaskConfig interference = baseline[0];
  long_job.execution_budget_us = 0x80000000U;
  long_job.period_us = UINT32_MAX;
  long_job.relative_deadline_us = UINT32_MAX;
  interference.period_us = 1;
  interference.relative_deadline_us = 1;
  interference.execution_budget_us = 2;
  pair[0] = &interference;
  pair[1] = &long_job;
  assert(rms_response_time_us(pair, 1, &response) == RMS_RESPONSE_EXCEEDS_DEADLINE);

  pair[0] = pair[1];
  assert(!rms_assign_priorities(pair, 2, 8, priorities));
}

static JobMeasurement *job_for(TaskId id)
{
  return &scheduler_find_worker(scheduler_get_runtime(id)->handle)->job;
}

static void fire(uint32_t timestamp)
{
  now = timestamp;
  TIM2_IRQHandler();
}

static void check_release_and_deadlines(void)
{
  assert(scheduler_init());
  assert(scheduler_register_task(TASK_1, 10));
  assert(scheduler_register_task(TASK_2, 9));
  assert(scheduler_register_task(TASK_3, 8));
  assert(scheduler_start());
  const TaskConfig *tasks[] = { &simulated[2], &simulated[0], &simulated[1] };
  now = UINT32_MAX - 15U;
  const uint32_t first = now + 8U;
  assert(periodic_release_start(tasks, 3, 8));
  assert(armed == first);

  fire(first);
  assert(notifications == 2 && yields == 1 && reads_at_yield == 2 && arrival_pulses == 1);
  assert(job_for(TASK_1)->record.scheduled_release_us == first);
  assert(job_for(TASK_2)->record.scheduled_release_us == first);
  metrics_switch_in(job_for(TASK_1), cycle_counter_now(), true);
  assert(armed == first + 7U);
  fire(armed);
  assert(notifications == 3 && job_for(TASK_3)->record.scheduled_release_us == UINT32_MAX);

  assert(armed == first + 20U);
  fire(armed);
  assert(periodic_release_stats().active_overruns == 1);
  assert(job_for(TASK_1)->record.job_id == 1 && !job_for(TASK_1)->record.deadline_missed);
  assert(armed == first + 21U && !deadline_high);
  fire(armed);
  assert(deadline_high && armed == first + 33U);
  assert(periodic_release_stats().deadline_misses == 1);
  now = first + 22U;
  metrics_complete(job_for(TASK_1), now, cycle_counter_now());
  assert(periodic_release_stats().deadline_misses == 1);
  fire(armed);
  assert(!deadline_high);
  metrics_complete(job_for(TASK_2), first + 40U, 0);
  assert(!job_for(TASK_2)->record.deadline_missed);

  fire(first + 125U);
  const PeriodicReleaseStats stats = periodic_release_stats();
  assert(stats.stale_drops == 7 && stats.active_overruns == 2 && stats.unavailable_drops == 0);
  assert(stats.deadline_misses == 2 && deadline_high);
  assert(job_for(TASK_1)->record.job_id == 7);
  assert(job_for(TASK_1)->record.scheduled_release_us == first + 120U);
  assert(job_for(TASK_1)->record.release_us == first + 125U);
  assert(job_for(TASK_2)->record.job_id == 4);
  assert(job_for(TASK_3)->active && job_for(TASK_3)->record.job_id == 1);
  assert(job_for(TASK_3)->record.deadline_missed);

  JobMetrics record;
  assert(metrics_pop(&record) && record.event == JOB_DEADLINE_PASSED && record.task_id == TASK_1);
  assert(record.switch_ins == 1 && record.scheduled_cycles == 21U * 180U);
  assert(metrics_pop(&record) && record.event == JOB_COMPLETED && record.deadline_missed);
  assert(record.scheduled_cycles == 22U * 180U);
  assert(metrics_pop(&record) && record.task_id == TASK_2 && !record.deadline_missed);
  assert(metrics_pop(&record) && record.event == JOB_DEADLINE_PASSED && record.task_id == TASK_3);
  assert(!metrics_pop(&record));
}

static void check_buffer(void)
{
  JobMeasurement job;
  const JobRelease release = { .relative_deadline_us = 1 };
  for (unsigned i = 0; i < METRICS_BUFFER_CAPACITY + 1U; ++i)
  {
    metrics_release(&job, TASK_1, &release);
    metrics_complete(&job, 2, 0);
  }
  const MetricsBufferStats stats = metrics_buffer_stats();
  assert(stats.peak_queued == METRICS_BUFFER_CAPACITY && stats.dropped == 1);
  assert(metrics_deadline_misses() == 2U + METRICS_BUFFER_CAPACITY + 1U);
  JobMetrics record;
  for (unsigned i = 0; i < METRICS_BUFFER_CAPACITY; ++i)
  {
    assert(metrics_pop(&record) && record.event == JOB_COMPLETED && record.deadline_missed);
  }
  assert(!metrics_pop(&record));
}

int main(void)
{
  check_analysis();
  check_release_and_deadlines();
  check_buffer();
  puts("Phase 4 priority, response-time, release, deadline, and buffer tests passed.");
  return 0;
}
