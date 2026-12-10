#include "aperiodic_arrival.h"
#include "aperiodic_queue.h"
#include "periodic_release.h"
#include "scheduler.h"
#include "tim2_alarm.h"
#include "tim2_dispatch.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static AperiodicQueue queue;
static AperiodicArrivalTrace trace;
static uint32_t now, compare, epoch;
static unsigned periodic_count[3], yields, offers_at_first_yield;
static bool armed;

static const TaskConfig periodic[] = {
  {TASK_1, "Task1", TASK_PERIODIC, 1000, 10000, 10000, 0, TRACE_TASK1},
  {TASK_2, "Task2", TASK_PERIODIC, 3000, 20000, 20000, 0, TRACE_TASK2},
  {TASK_3, "Task3", TASK_PERIODIC, 5000, 50000, 50000, 0, TRACE_TASK3}
};

void TIM2_IRQHandler(void);
uint32_t time_now_us(void) { return now; }
void tim2_alarm_start(uint32_t timestamp) { compare = timestamp; armed = true; }
void tim2_alarm_arm(uint32_t timestamp) { assert(armed); compare = timestamp; }
void tim2_alarm_stop(void) { armed = false; }
void tim2_alarm_pend(void) { compare = now; }
void tim2_alarm_acknowledge(void) {}
void trace_set(TraceChannel channel) { assert(channel == TRACE_ARRIVAL); }
void trace_reset(TraceChannel channel) { assert(channel == TRACE_ARRIVAL); }
uint32_t metrics_deadline_misses(void) { return 0; }

const TaskRuntime *scheduler_get_runtime(TaskId id)
{
  static const TaskRuntime registered = {0};
  return id <= TASK_3 ? &registered : NULL;
}

SchedulerReleaseResult scheduler_release_from_isr(TaskId id, const JobRelease *release, BaseType_t *woken)
{
  const uint32_t expected = epoch + periodic_count[id] * periodic[id].period_us;
  assert(release->scheduled_us == expected && release->actual_us == expected);
  assert(release->job_id == ++periodic_count[id]);
  *woken = pdTRUE;
  return SCHEDULER_RELEASE_ACCEPTED;
}

bool scheduler_check_deadline_from_isr(TaskId id, uint32_t timestamp, uint32_t *alarm)
{
  (void)id;
  (void)timestamp;
  (void)alarm;
  return false;
}

void test_yield_from_isr(BaseType_t woken)
{
  if (woken == pdTRUE && yields++ == 0U)
  {
    assert(periodic_count[0] == 1 && periodic_count[1] == 1 && periodic_count[2] == 1);
    offers_at_first_yield = (unsigned)trace.offered;
  }
}

static void check_generator(void)
{
  AperiodicArrivalConfig cfg = { .model=ARRIVAL_DETERMINISTIC, .interval_us=10000 };
  AperiodicArrivalGenerator gen, copy;
  uint32_t first, second;
  assert(aperiodic_arrival_init(&gen, &cfg));
  for (unsigned i = 0; i < 1000U; ++i)
  {
    assert(aperiodic_arrival_next(&gen, &first) && first == i * 10000U);
  }
  cfg.model = ARRIVAL_BURST;
  cfg.burst_jobs = 4;
  cfg.burst_spacing_us = 500;
  cfg.burst_period_us = 40000;
  assert(aperiodic_arrival_init(&gen, &cfg));
  for (unsigned i = 0; i < 333U; ++i)
  {
    assert(aperiodic_arrival_next(&gen, &first) && first == (i / 4U) * 40000U + (i % 4U) * 500U);
  }

  cfg.model = ARRIVAL_POISSON;
  cfg.seed = APERIODIC_DEFAULT_SEED;
  assert(aperiodic_arrival_init(&gen, &cfg) && aperiodic_arrival_init(&copy, &cfg));
  assert(aperiodic_arrival_next(&gen, &first) && first == 0);
  assert(aperiodic_arrival_next(&copy, &second) && second == 0);
  AperiodicArrivalGenerator other_seed;
  ++cfg.seed;
  assert(aperiodic_arrival_init(&other_seed, &cfg));
  assert(aperiodic_arrival_next(&other_seed, &second));
  double sum = 0, squares = 0;
  unsigned long_tail = 0;
  uint32_t previous = 0;
  const unsigned count = 100000;
  for (unsigned i = 0; i < count; ++i)
  {
    assert(aperiodic_arrival_next(&gen, &first) && aperiodic_arrival_next(&copy, &second) && first == second);
    if (i == 0U)
    {
      uint32_t changed;
      assert(aperiodic_arrival_next(&other_seed, &changed) && changed != first);
    }
    const uint32_t gap = first - previous;
    assert(gap >= 1);
    sum += gap;
    squares += (double)gap * gap;
    long_tail += gap > 30000U;
    previous = first;
  }
  const double mean = sum / count;
  const double cv = sqrt(squares / count - mean * mean) / mean;
  const double tail = (double)long_tail / count;
  assert(fabs(mean - 10000.0) < 150.0 && fabs(cv - 1.0) < 0.025 && fabs(tail - exp(-3.0)) < 0.004);
  printf("Poisson n=%u mean=%.3f us CV=%.5f P(gap>3*mean_parameter)=%.5f\n", count, mean, cv, tail);

  cfg.seed = 0U;
  assert(!aperiodic_arrival_init(&gen, &cfg));
  cfg.seed = 1U;
  cfg.interval_us = 0U;
  assert(!aperiodic_arrival_init(&gen, &cfg));
  cfg.interval_us = INT32_MAX;
  assert(!aperiodic_arrival_init(&gen, &cfg));
  cfg.model = ARRIVAL_DETERMINISTIC;
  uint32_t too_long[2];
  uint8_t results[2];
  assert(!aperiodic_trace_prepare(&trace, too_long, results, 2, &cfg, 5000));
  assert(!aperiodic_trace_prepare(&trace, too_long, results, 0, &cfg, 0));
  cfg.model = ARRIVAL_BURST;
  cfg.burst_period_us = 1500U;
  assert(!aperiodic_arrival_init(&gen, &cfg));
  cfg.burst_jobs = 0U;
  assert(!aperiodic_arrival_init(&gen, &cfg));
}

static void check_accounting(AperiodicQueueStats s)
{
  assert(s.offered == s.admitted + s.rejected);
  assert(s.admitted == s.pending + s.executing + s.completed + s.removed_for_test);
}

static void check_queue(void)
{
  aperiodic_queue_init(&queue);
  AperiodicJob job;
  uint32_t pending;
  assert(aperiodic_queue_empty(&queue) && !aperiodic_queue_peek(&queue, &job));
  assert(!aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_TEST));
  for (uint32_t id = 1; id <= 64; ++id)
  {
    job = (AperiodicJob){ .id = id, .remaining_iterations = 123 };
    assert(aperiodic_queue_enqueue_from_isr(&queue, &job, &pending) && pending == id);
  }
  assert(aperiodic_queue_full(&queue));
  job.id = 65;
  assert(!aperiodic_queue_enqueue_from_isr(&queue, &job, &pending) && pending == 64);
  assert(aperiodic_queue_peek(&queue, &job) && job.id == 1);
  assert(aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_EXECUTION) && job.id == 1);
  assert(!aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_EXECUTION));
  assert(!aperiodic_queue_complete(&queue, 2));
  assert(aperiodic_queue_complete(&queue, 1) && !aperiodic_queue_complete(&queue, 1));
  for (uint32_t id = 2; id <= 64; ++id)
  {
    assert(aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_TEST) && job.id == id);
    job.id = id + 64U;
    assert(aperiodic_queue_enqueue_from_isr(&queue, &job, &pending));
  }
  for (uint32_t id = 66; id <= 128; ++id)
  {
    assert(aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_TEST) && job.id == id);
  }
  const AperiodicQueueStats stats = aperiodic_queue_stats(&queue);
  assert(stats.rejected == 1 && stats.completed == 1 && stats.peak_pending == 64);
  assert(aperiodic_queue_empty(&queue));
  check_accounting(stats);
  aperiodic_queue_reset(&queue);
  assert(aperiodic_queue_stats(&queue).offered == 0);
}

static void offer(uint32_t id, uint32_t scheduled, AperiodicArrivalSample *sample)
{
  const AperiodicJob job = { .id = id, .scheduled_us = scheduled, .actual_us = now };
  uint32_t pending;
  sample->status = aperiodic_queue_enqueue_from_isr(&queue, &job, &pending) ? ARRIVAL_ADMITTED : ARRIVAL_REJECTED;
  sample->actual_us = now;
  sample->occupancy = (uint8_t)pending;
}

static bool service_arrivals(uint32_t timestamp, BaseType_t *woken, uint32_t *next)
{
  (void)woken;
  return aperiodic_trace_service(&trace, timestamp, offer, next);
}

static void check_saturation(void)
{
  const AperiodicArrivalConfig cfg = { .model=ARRIVAL_DETERMINISTIC, .interval_us=10000 };
  static uint32_t times[APERIODIC_TRACE_JOBS];
  static uint8_t outcomes[APERIODIC_TRACE_JOBS];
  assert(aperiodic_trace_prepare(&trace, times, outcomes, APERIODIC_TRACE_JOBS, &cfg, 0));
  trace.epoch_us = 0x1000U;
  Tim2EventSource source = { .first_us = trace.epoch_us, .service = service_arrivals };
  now = trace.epoch_us;
  assert(tim2_dispatch_start(&source, 1));
  while (armed)
  {
    now = compare;
    TIM2_IRQHandler();
  }
  const AperiodicQueueStats stats = aperiodic_queue_stats(&queue);
  assert(trace.offered == APERIODIC_TRACE_JOBS && stats.offered == APERIODIC_TRACE_JOBS);
  assert(stats.admitted == 64 && stats.pending == 64 && stats.rejected == APERIODIC_TRACE_JOBS - 64);
  assert(stats.executing == 0 && stats.completed == 0 && stats.removed_for_test == 0);
  check_accounting(stats);
  for (uint32_t id = 1; id <= 64; ++id)
  {
    AperiodicJob job;
    assert(aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_TEST) && job.id == id);
  }
  aperiodic_queue_reset(&queue);
}

static void check_mixed(void)
{
  const AperiodicArrivalConfig cfg = {
    .model=ARRIVAL_BURST, .burst_jobs=10, .burst_spacing_us=0, .burst_period_us=10000
  };
  uint32_t times[10];
  uint8_t outcomes[10];
  assert(aperiodic_trace_prepare(&trace, times, outcomes, 10, &cfg, 100));
  now = UINT32_MAX - 105U;
  epoch = now + 100U;
  trace.epoch_us = epoch;
  const TaskConfig *tasks[] = { &periodic[0], &periodic[1], &periodic[2] };
  Tim2EventSource sources[2];
  assert(periodic_release_prepare(tasks, 3, epoch, &sources[0]));
  sources[1] = (Tim2EventSource){ .first_us = epoch, .service = service_arrivals };
  assert(tim2_dispatch_start(sources, 2));
  now = compare;
  assert(now == epoch);
  TIM2_IRQHandler();
  assert(trace.offered == 8 && offers_at_first_yield == 8 && trace.deferred_batches == 1);
  assert(compare == epoch + 25U);
  now = compare;
  TIM2_IRQHandler();
  assert(trace.offered == 10);
  AperiodicArrivalGenerator generator;
  AperiodicArrivalSample sample;
  assert(aperiodic_arrival_init(&generator, &cfg));
  for (size_t i = 0; i < trace.offered; ++i)
  {
    assert(aperiodic_trace_read(&trace, &generator, i, &sample));
    assert(sample.offset_us == 0 && sample.status == ARRIVAL_ADMITTED && sample.occupancy == i + 1U);
  }
  assert(sample.actual_us == epoch + 25U);
  while (compare - epoch < 100000U)
  {
    now = compare;
    TIM2_IRQHandler();
  }
  assert(periodic_count[0] == 10 && periodic_count[1] == 5 && periodic_count[2] == 2 && yields == 10);
  periodic_release_close();
  now = compare;
  TIM2_IRQHandler();
  assert(!armed);
  assert(periodic_count[0] == 10 && periodic_count[1] == 5 && periodic_count[2] == 2);
  check_accounting(aperiodic_queue_stats(&queue));

  // An overdue interrupt delivers the original planned timestamp and records lateness.
  assert(aperiodic_trace_prepare(&trace, times, outcomes, 1, &cfg, 0));
  trace.epoch_us = now + 10U;
  sources[1].first_us = trace.epoch_us;
  assert(tim2_dispatch_start(&sources[1], 1));
  now = compare + 100U;
  TIM2_IRQHandler();
  assert(!armed && trace.offered == 1 && times[0] - trace.epoch_us == 100U);

  // An explicit stop leaves planned arrivals unoffered and TIM2 timestamps intact.
  assert(aperiodic_trace_prepare(&trace, times, outcomes, 1, &cfg, 0));
  trace.epoch_us = now + 100U;
  sources[1].first_us = trace.epoch_us;
  assert(tim2_dispatch_start(&sources[1], 1));
  const uint32_t stopped_at = now;
  tim2_dispatch_stop();
  assert(!armed && now == stopped_at && trace.offered == 0 && !aperiodic_trace_read(&trace, &generator, 0, &sample));
  aperiodic_queue_reset(&queue);
  assert(aperiodic_queue_empty(&queue));
}

int main(void)
{
  check_generator();
  check_queue();
  check_saturation();
  check_mixed();
  puts("Phase 5 generator, queue, and mixed TIM2 dispatch tests passed.");
  return 0;
}
