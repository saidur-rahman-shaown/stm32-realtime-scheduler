#include "aperiodic_arrival.h"
#include "cycle_counter.h"
#include "periodic_release.h"
#include "scheduler.h"
#include "scheduler_background.h"
#include "scheduler_trace.h"
#include "timebase.h"
#include "tim2_alarm.h"
#include "workload_calibration.h"

#include <setjmp.h>
#include <stdio.h>

static const TaskConfig tasks[] = {
  { TASK_1, "Task1", TASK_PERIODIC, 1000, 10000, 10000, 0, TRACE_TASK1 },
  { TASK_2, "Task2", TASK_PERIODIC, 3000, 20000, 20000, 0, TRACE_TASK2 },
  { TASK_3, "Task3", TASK_PERIODIC, 5000, 50000, 50000, 0, TRACE_TASK3 },
  { TASK_APERIODIC, "Aperiodic", TASK_EVENT_DRIVEN, 2000, 0, 0, 0, TRACE_APERIODIC }
};

static uint32_t now, cycles, pending_notification;
static unsigned notifications, entered_wait, executed;
static bool inject_between_check_and_wait;
static bool trace_high[TRACE_CHANNEL_COUNT];
static TaskHandle_t background;
static void (*worker_entry)(void *);
static jmp_buf task_blocked;
static BackgroundSnapshot boundary;
static uint32_t first_scheduled;

void TIM2_IRQHandler(void);

uint32_t time_now_us(void) { return now; }
uint32_t cycle_counter_now(void) { return cycles; }
uint32_t cycle_counter_elapsed(uint32_t from, uint32_t to) { return to - from; }
void trace_set(TraceChannel channel) { trace_high[channel] = true; }
void trace_reset(TraceChannel channel) { trace_high[channel] = false; }
const TaskConfig *tasks_get_config(TaskId id) { return &tasks[id]; }
TaskRuntime *scheduler_find_worker(const void *handle) { (void)handle; return NULL; }

bool workload_calibrate(uint32_t us, uint32_t *iterations)
{
  assert(us == 2000);
  *iterations = 5;
  return true;
}

TaskHandle_t xTaskCreateStatic(void (*entry)(void *), const char *name, uint32_t depth,
                               void *argument, UBaseType_t priority, StackType_t *stack,
                               StaticTask_t *tcb)
{
  assert(entry && name && depth == 192 && !argument && stack && priority == 2);
  worker_entry = entry;
  background = tcb;
  return tcb;
}

void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken)
{
  assert(task == background);
  ++notifications;
  ++pending_notification;
  *woken = pdTRUE;
}

static bool offer_job(uint32_t id, uint32_t scheduled)
{
  BaseType_t woken = pdFALSE;
  uint32_t pending;
  const bool admitted = scheduler_background_offer_from_isr(id, scheduled, now, &pending, &woken);
  assert(pending <= APERIODIC_PENDING_CAPACITY);
  assert((woken == pdTRUE) == (admitted && pending == 1));
  return admitted;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, uint32_t timeout)
{
  assert(clear == pdTRUE && timeout == portMAX_DELAY);
  ++entered_wait;
  if (inject_between_check_and_wait)
  {
    inject_between_check_and_wait = false;
    assert(offer_job(1, first_scheduled));
  }
  if (pending_notification == 0U)
  {
    assert(!trace_high[TRACE_APERIODIC]);
    longjmp(task_blocked, 1);
  }
  const uint32_t notifications_taken = pending_notification;
  pending_notification = 0U;
  return notifications_taken;
}

static uint32_t xorshift(uint32_t value)
{
  value ^= value << 13;
  value ^= value >> 17;
  return value ^ (value << 5);
}

void tasks_execute(uint32_t iterations)
{
  assert(iterations == 5 && trace_high[TRACE_APERIODIC]);
  ++executed;
  uint32_t state = 0xA341316C;
  uint32_t expected = state;
  for (unsigned i = 0; i < iterations; ++i)
  {
    state = xorshift(state);
    cycles += 180U;
    ++now;
    if (executed == 1 && i == 1)
    {
      const uint32_t saved_state = state;
      scheduler_trace_switched_out(background);
      scheduler_trace_switched_in(NULL);
      assert(!trace_high[TRACE_APERIODIC]);
      assert(offer_job(2, now) && offer_job(3, now));
      scheduler_background_snapshot_from_isr(&boundary, cycles);
      assert(boundary.counts.executing == 1 && boundary.executing_id == 1);
      assert(boundary.counts.pending == 2 && boundary.pending_ids[0] == 2 && boundary.pending_ids[1] == 3);
      assert(boundary.counts.completed == 0);
      assert(boundary.executing_scheduled_cycles == 360);
      cycles += 1800U;
      now += 10U;
      scheduler_trace_switched_out(NULL);
      scheduler_trace_switched_in(background);
      assert(trace_high[TRACE_APERIODIC] && state == saved_state);
    }
    expected = xorshift(expected);
  }
  assert(state == expected);
}

static void run_until_blocked(void)
{
  if (setjmp(task_blocked) == 0)
  {
    worker_entry(NULL);
  }
}

static void check_worker(void)
{
  assert(scheduler_background_init());
  scheduler_trace_switched_in(background);
  run_until_blocked();
  assert(entered_wait == 1 && executed == 0);
  now = UINT32_MAX - 4U;
  first_scheduled = now - 2U;
  cycles = UINT32_MAX - 250U;
  inject_between_check_and_wait = true;
  run_until_blocked();
  assert(executed == 3 && notifications == 2);
  JobMetrics result;
  for (unsigned id = 1; id <= 3; ++id)
  {
    assert(metrics_pop(&result) && result.job_id == id && result.task_id == TASK_APERIODIC);
    assert(result.scheduled_cycles == 900 && !result.deadline_missed);
    assert(result.switch_ins == (id == 1 ? 2U : 1U) && result.preemptions == (id == 1 ? 1U : 0U));
    assert(result.queue_occupancy_at_arrival == (id == 3 ? 2U : 1U));
    if (id == 1)
    {
      assert(result.release_us - result.scheduled_release_us == 2U);
      assert(result.first_start_us == result.release_us && result.completion_us - result.release_us == 15U);
    }
  }
  assert(!metrics_pop(&result));

  for (unsigned id = 4; id < 68; ++id)
  {
    assert(offer_job(id, now));
  }
  assert(!offer_job(68, now));
  run_until_blocked();
  for (unsigned id = 4; id < 68; ++id)
  {
    assert(metrics_pop(&result) && result.job_id == id);
  }
  const AperiodicQueueStats result_counts = scheduler_background_stats();
  assert(result_counts.offered == 68 && result_counts.admitted == 67 && result_counts.rejected == 1);
  assert(result_counts.completed == 67 && result_counts.pending == 0 && result_counts.executing == 0);
  assert(result_counts.peak_pending == 64 && !trace_high[TRACE_APERIODIC]);
}

static bool alarm_enabled;
static uint32_t compare, epoch, cutoff;
static unsigned periodic_count[3], yields;
static uint32_t unoffered;
static bool closed;
static AperiodicArrivalTrace arrivals;

void tim2_alarm_start(uint32_t us) { assert(!alarm_enabled); alarm_enabled = true; compare = us; }
void tim2_alarm_arm(uint32_t us) { compare = us; }
void tim2_alarm_acknowledge(void) {}
void tim2_alarm_stop(void) { alarm_enabled = false; }
void tim2_alarm_pend(void) { compare = now; }

const TaskRuntime *scheduler_get_runtime(TaskId id)
{
  static const TaskRuntime registered = {0};
  return id <= TASK_3 ? &registered : NULL;
}

bool scheduler_check_deadline_from_isr(TaskId id, uint32_t when, uint32_t *alarm)
{
  (void)id;
  (void)when;
  (void)alarm;
  return false;
}

SchedulerReleaseResult scheduler_release_from_isr(TaskId id, const JobRelease *release, BaseType_t *woken)
{
  assert(!closed && release->scheduled_us == epoch + periodic_count[id] * tasks[id].period_us);
  ++periodic_count[id];
  *woken = pdTRUE;
  return SCHEDULER_RELEASE_ACCEPTED;
}

static void record_arrival(uint32_t id, uint32_t scheduled, AperiodicArrivalSample *sample)
{
  assert(!closed && id <= 2 && scheduled == now && sample->actual_us == now);
  sample->status = ARRIVAL_ADMITTED;
}

static bool replay(uint32_t us, BaseType_t *woken, uint32_t *next)
{
  (void)woken;
  return !closed && aperiodic_trace_service(&arrivals, us, record_arrival, next);
}

static bool close_window(uint32_t us, BaseType_t *woken, uint32_t *next)
{
  (void)woken;
  if (time_reached_us(us, cutoff))
  {
    closed = true;
    unoffered = periodic_release_close_at_from_isr(cutoff);
    return false;
  }
  *next = cutoff;
  return true;
}

void test_yield_from_isr(BaseType_t woken)
{
  if (woken == pdTRUE)
  {
    ++yields;
    assert(arrivals.offered == yields);
  }
}

static void check_window(void)
{
  uint32_t stamps[2];
  uint8_t outcomes[2];
  const AperiodicArrivalConfig cfg = { .model = ARRIVAL_DETERMINISTIC, .interval_us = 10000 };
  assert(!aperiodic_trace_prepare_window(&arrivals, stamps, outcomes, 1, &cfg, 20000));
  assert(aperiodic_trace_prepare_window(&arrivals, stamps, outcomes, 2, &cfg, 20000));
  now = UINT32_MAX - 20U;
  epoch = now + 10U;
  cutoff = epoch + 20000U;
  arrivals.epoch_us = epoch;
  const TaskConfig *periodic[] = { &tasks[0], &tasks[1], &tasks[2] };
  Tim2EventSource sources[] = { { cutoff, close_window }, {0}, { epoch, replay } };
  assert(periodic_release_prepare(periodic, 3, epoch, &sources[1]));
  periodic_release_set_cutoff(cutoff);
  assert(tim2_dispatch_start(sources, 3));
  for (unsigned i = 0; i < 3; ++i)
  {
    assert(alarm_enabled && compare == epoch + i * 10000U);
    now = compare;
    TIM2_IRQHandler();
  }
  assert(!tim2_dispatch_running() && !alarm_enabled && closed && unoffered == 0);
  assert(yields == 2 && periodic_count[0] == 2 && periodic_count[1] == 1 && periodic_count[2] == 1);
  assert(arrivals.offered == 2);
  assert(aperiodic_trace_prepare_window(&arrivals, stamps, outcomes, 2, &cfg, 20000));
  arrivals.epoch_us = epoch;
  uint32_t next;
  assert(!aperiodic_trace_service(&arrivals, cutoff - 1U, record_arrival, &next));
  assert(arrivals.offered == 0);
}

static void check_telemetry_capacity(void)
{
  JobMeasurement job;
  const JobRelease release = { .job_id = 99 };
  for (unsigned i = 0; i <= METRICS_BUFFER_CAPACITY; ++i)
  {
    metrics_release(&job, TASK_APERIODIC, &release);
    metrics_complete(&job, 0, 0);
  }
  const MetricsBufferStats stats = metrics_buffer_stats();
  assert(stats.dropped == 1 && stats.queued == METRICS_BUFFER_CAPACITY && stats.peak_queued == stats.queued);
  assert(scheduler_background_stats().rejected == 1);
}

int main(void)
{
  check_worker();
  check_window();
  check_telemetry_capacity();
  puts("Phase 6 worker, wakeup race, preemption metrics, wraparound, cutoff and capture-overflow tests passed.");
  return 0;
}
