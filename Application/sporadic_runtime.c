#include "sporadic_runtime.h"

#include "cycle_counter.h"
#include "main.h"
#include "mixed_config.h"
#ifdef REALTIME_PHASE8
#include "rms_experiment.h"
#endif
#include "scheduler.h"
#include "tim2_dispatch.h"
#include "timebase.h"
#include "workload.h"
#include "workload_calibration.h"

enum { POLICY_ERROR = 1, GRANT_OVERRUN, EVENT_OVERFLOW, FIFO_ERROR };

static SporadicServer server;
static SporadicRuntimeStats stats;
static AperiodicQueue queue;
static JobMeasurement measurement;
static AperiodicJob job;
static WorkloadProgress progress;
static SporadicAuditTerminal terminal;
static uint32_t grant_steps;
static SporadicEvent events[SPORADIC_EVENT_CAPACITY];
static StaticTask_t tcb;
static StackType_t stack[SPORADIC_STACK_WORDS];
static TaskHandle_t handle;
static uint32_t iterations;
static size_t event_count;
static uint32_t window_start;
static uint32_t window_end;
static uint32_t drain_end_us;
static uint32_t selected_at;
static uint32_t switched_out_at;
static uint32_t alarm_us;
static uint32_t alarm_cycles;
static bool selected;
static bool switched_out;
static bool capture_live;
static bool cutoff_seen;
static bool selected_measured;
static bool timer_armed;
static bool stop_requested;
static bool waiting;
static bool budget_blocked;
static bool stopping;
static bool timed_out;

_Static_assert(sizeof(SporadicEvent) == 8, "Audit event storage");

static bool has_work(void)
{
  return queue.stats.pending != 0U || queue.stats.executing != 0U;
}

static uint32_t in_window(uint32_t begin, uint32_t end)
{
  if (sporadic_time_reached(window_start, begin))
  {
    begin = window_start;
  }
  if (sporadic_time_reached(end, window_end))
  {
    end = window_end;
  }
  return sporadic_time_reached(end, begin) ? end - begin : 0U;
}

static void audit_snapshot(SporadicAuditSnapshot *result, uint32_t now)
{
  const bool running = server.state == SPORADIC_RUNNING;
  *result = (SporadicAuditSnapshot){
    .present = 1U, .cycles = now, .ordinal = event_count, .credit = server.available_budget,
    .job_id = queue.executing_id,
    .remaining = queue.executing_id ? job.remaining_iterations - progress.index : 0U,
    .job_cycles = queue.executing_id ? measurement.record.scheduled_cycles : 0U,
    .grant = running ? server.dispatch_grant : 0U,
    .used = running ? now - server.dispatch_at : 0U,
    .steps = running ? grant_steps : 0U, .charged = stats.charged_cycles,
    .merges = server.replenishments.delayed_merges, .count = server.replenishments.count
  };
  if (measurement.segment_open)
    result->job_cycles += now - measurement.segment_start_cycles;
  for (unsigned i = 0; i < result->count; ++i)
    result->pending[i] = server.replenishments.entries[i];
}

static void fail(uint32_t reason, uint32_t now)
{
  if (stats.failure != 0U)
    return;
  stats.failure = reason;
  metrics_switch_out(&measurement, now);
  audit_snapshot(&terminal.failure, now);
  if (selected_measured)
  {
    stats.scheduled_cycles += now - selected_at;
    stats.scheduled_window_cycles += in_window(selected_at, now);
    selected_measured = false;
  }
  timer_armed = false;
  stop_requested = false;
  trace_reset(TRACE_APERIODIC);
  trace_reset(TRACE_SERVER);
}

static bool audit_space(uint32_t now)
{
  if (event_count < SPORADIC_EVENT_CAPACITY)
    return true;
  ++stats.log_dropped;
  fail(EVENT_OVERFLOW, now);
  return false;
}

static void record(SporadicEventKind kind, uint32_t now, uint32_t value, uint32_t extra)
{
  events[event_count++] = (SporadicEvent){now, ((uint32_t)kind << 28) | (extra << SPORADIC_VALUE_BITS) | value};
}

static void advance(uint32_t now)
{
  if (stats.failure != 0U)
  {
    return;
  }
  const unsigned before = server.replenishments.count;
  const uint32_t credit = server.available_budget;
  if (before != 0U && sporadic_time_reached(now, server.replenishments.entries[0].due) &&
      !audit_space(now))
    return;
  if (!sporadic_server_advance(&server, now))
    fail(POLICY_ERROR, now);
  else if (server.available_budget != credit)
    record(SERVER_REFILL, now, server.available_budget - credit, before - server.replenishments.count);
}

static bool settle(SporadicEventKind event, SporadicStopReason reason, uint32_t now)
{
  if (server.state != SPORADIC_RUNNING)
  {
    return false;
  }
  timer_armed = false;
  if (stop_requested && now - alarm_cycles > stats.max_alarm_to_stop_cycles)
  {
    stats.max_alarm_to_stop_cycles = now - alarm_cycles;
  }
  stop_requested = false;
  if (measurement.active)
  {
    metrics_switch_out(&measurement, now);
  }
  const uint32_t start = server.dispatch_at;
  const uint32_t used = now - start;
  if (used > server.dispatch_grant)
  {
    ++stats.overruns;
    fail(GRANT_OVERRUN, now);
  }
  advance(now);
  if (stats.failure == 0U && audit_space(now))
  {
    if (!sporadic_server_stop(&server, now, used, reason))
    {
      fail(POLICY_ERROR, now);
    }
    else
    {
      stats.charged_cycles += used;
      stats.charged_window_cycles += in_window(start, now);
      if (server.replenishments.count > stats.peak_replenishments)
      {
        stats.peak_replenishments = server.replenishments.count;
      }
      record(event, now, used, grant_steps);
      tim2_dispatch_request_service_serialized();
      return true;
    }
  }
  tim2_dispatch_request_service_serialized();
  return false;
}

static bool eligible(void)
{
  return capture_live && !stopping && stats.failure == 0U && has_work() &&
         server.available_budget >= SPORADIC_MIN_GRANT;
}

static void start_job(void)
{
  const JobRelease release = {
    .job_id = job.id, .scheduled_us = job.scheduled_us, .actual_us = job.actual_us,
    .queue_occupancy_at_arrival = job.queue_occupancy_at_arrival
  };
  metrics_release(&measurement, TASK_APERIODIC, &release);
  workload_begin(&progress);
}

static void dispatch(void)
{
  if (!audit_space(cycle_counter_now()))
    return;
  if (!measurement.active)
  {
    if (!aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_EXECUTION))
    {
      fail(FIFO_ERROR, cycle_counter_now());
      return;
    }
    start_job();
  }
  const uint32_t anchor_us = time_now_us();
  const uint32_t now = cycle_counter_now();
  advance(now);
  uint32_t grant;
  if (stats.failure != 0U || !audit_space(now) || !sporadic_server_set_work(&server, now, true) ||
      !sporadic_server_dispatch(&server, now, &grant))
  {
    fail(POLICY_ERROR, now);
    return;
  }
  metrics_switch_in(&measurement, now, true);
  budget_blocked = false;
  grant_steps = 0U;
  record(SERVER_GRANT, now, grant, job.id);
  alarm_us = anchor_us + (grant - SPORADIC_GUARD_CYCLES) / SPORADIC_CYCLES_PER_US;
  timer_armed = true;
  tim2_dispatch_request_service_serialized();
}

static void run_chunk(void)
{
  trace_set(TRACE_APERIODIC);
  const uint32_t start = cycle_counter_now();
  const bool done = workload_step(&progress, job.remaining_iterations);
  const uint32_t end = cycle_counter_now();
  trace_reset(TRACE_APERIODIC);
  const uint32_t elapsed = end - start;
  stats.chunk_cycles += elapsed;
  ++grant_steps;
  if (elapsed > stats.max_chunk_cycles)
  {
    stats.max_chunk_cycles = elapsed;
  }
  if (end - server.dispatch_at > server.dispatch_grant)
  {
    settle(SERVER_ABORT_STOP, SPORADIC_STOP_CHECKPOINT, end);
    return;
  }
  if (done)
  {
    if (queue.executing_id != job.id)
    {
      fail(FIFO_ERROR, end);
      return;
    }
    const uint32_t end_us = time_now_us();
    if (settle(SERVER_COMPLETE_STOP, queue.stats.pending ? SPORADIC_STOP_CHECKPOINT : SPORADIC_STOP_SUSPEND,
               cycle_counter_now()))
    {
      metrics_complete(&measurement, end_us, end);
      (void)aperiodic_queue_complete(&queue, job.id);
    }
  }
}

static void worker(void *argument)
{
  (void)argument;
  for (;;)
  {
    taskENTER_CRITICAL();
    const uint32_t now = cycle_counter_now();
    if (server.state == SPORADIC_RUNNING && stats.failure == 0U)
    {
      if (!stopping && !stop_requested && now - server.dispatch_at < server.dispatch_grant - SPORADIC_GUARD_CYCLES)
      {
        /* BASEPRI masks the compare and PendSV between this check and the
         * end of the one bounded chunk. TIM5 can still preempt the chunk. */
        run_chunk();
      }
      else
      {
        settle(stopping ? SERVER_ABORT_STOP : SERVER_CHECKPOINT, SPORADIC_STOP_CHECKPOINT, now);
      }
      taskEXIT_CRITICAL();
      continue;
    }

    if (capture_live && !stopping && has_work())
    {
      advance(now);
      if (eligible())
      {
        dispatch();
        taskEXIT_CRITICAL();
        continue;
      }
      if (stats.failure == 0U && !budget_blocked)
      {
        budget_blocked = true;
        ++stats.suspensions;
        stats.unusable_grants += server.available_budget != 0U;
      }
    }
    waiting = true;
    taskEXIT_CRITICAL();
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
}

bool sporadic_runtime_init(uint32_t budget_us)
{
  const TaskConfig *task = tasks_get_config(TASK_APERIODIC);
  uint32_t budget;
  uint32_t period;
  if (SystemCoreClock != SPORADIC_CYCLES_PER_US * 1000000U ||
      task == NULL || task->type != TASK_EVENT_DRIVEN ||
      !sporadic_units_from_us(budget_us, SPORADIC_CYCLES_PER_US, &budget) ||
      !sporadic_units_from_us(MIXED_SERVER_PERIOD_US, SPORADIC_CYCLES_PER_US, &period) ||
      budget < SPORADIC_MIN_GRANT || budget > SPORADIC_VALUE_MASK ||
      !workload_calibrate_chunked(task->execution_budget_us, &iterations) ||
      iterations == 0U || iterations > SPORADIC_EXTRA_MAX * WORKLOAD_CHUNK_ITERATIONS ||
      !sporadic_server_init(&server, (SporadicServerConfig){budget, period, SPORADIC_REPLENISHMENT_MAX}, cycle_counter_now()))
  {
    return false;
  }
  aperiodic_queue_init(&queue);
#ifdef REALTIME_PHASE8
  const UBaseType_t priority = rms_experiment_server_priority();
  if (priority == 0U)
    return false;
#else
  const UBaseType_t priority = SPORADIC_WORKER_PRIORITY;
#endif
  handle = xTaskCreateStatic(worker, "Sporadic", SPORADIC_STACK_WORDS, NULL,
                             priority, stack, &tcb);
  return handle != NULL;
}

void sporadic_runtime_start(uint32_t epoch_us, uint32_t cutoff_us, uint32_t drain_until_us)
{
  taskENTER_CRITICAL();
  const uint32_t reference_us = time_now_us();
  const uint32_t reference_cycles = cycle_counter_now();
  window_start = reference_cycles + (epoch_us - reference_us) * SPORADIC_CYCLES_PER_US;
  window_end = reference_cycles + (cutoff_us - reference_us) * SPORADIC_CYCLES_PER_US;
  drain_end_us = drain_until_us;
  capture_live = true;
  taskEXIT_CRITICAL();
}

bool sporadic_runtime_offer_from_isr(uint32_t id, uint32_t scheduled, uint32_t actual,
                                     uint32_t *pending, BaseType_t *woken)
{
  (void)woken; /* The last TIM2 source wakes the worker after the entire batch. */
  const AperiodicJob offered = {.id = id, .scheduled_us = scheduled, .actual_us = actual,
    .budget_us = tasks_get_config(TASK_APERIODIC)->execution_budget_us, .remaining_iterations = iterations};
  return aperiodic_queue_enqueue_from_isr(&queue, &offered, pending);
}

bool sporadic_runtime_service(uint32_t now_us, BaseType_t *woken, uint32_t *next_us)
{
  const uint32_t service_us = time_now_us();
  const uint32_t now = cycle_counter_now();
  if (stopping)
  {
    return false;
  }
  if (cutoff_seen && time_reached_us(service_us, drain_end_us))
  {
    timed_out = has_work();
    if (timed_out)
    {
      terminal.timeout_present = 1U;
      terminal.timeout_cycles = now;
    }
    stopping = true;
    timer_armed = false;
    return false;
  }
  if (timer_armed && time_reached_us(service_us, alarm_us))
  {
    timer_armed = false;
    stop_requested = true;
    alarm_cycles = now;
    const uint32_t late = service_us - alarm_us;
    if (late > stats.max_alarm_late_us)
    {
      stats.max_alarm_late_us = late;
    }
  }
  advance(now);
  if (waiting && eligible() && server.state != SPORADIC_RUNNING)
  {
    waiting = false;
    vTaskNotifyGiveFromISR(handle, woken);
  }

  *next_us = drain_end_us;
  if (timer_armed && alarm_us - now_us < *next_us - now_us)
  {
    *next_us = alarm_us;
  }
  uint32_t due;
  if (stats.failure == 0U && sporadic_server_next_replenishment(&server, &due))
  {
    /* Sample DWT before TIM2. Round up and add a tick for the TIM2 phase. */
    const uint32_t reference_us = time_now_us();
    const uint32_t candidate = reference_us + 1U + (due - now + SPORADIC_CYCLES_PER_US - 1U) / SPORADIC_CYCLES_PER_US;
    if (candidate - now_us < *next_us - now_us)
    {
      *next_us = candidate;
    }
  }
  return true;
}

void sporadic_runtime_cutoff(BackgroundSnapshot *snapshot, uint32_t now)
{
  cutoff_seen = true;
  snapshot->counts = aperiodic_queue_snapshot(&queue, &snapshot->executing_id, snapshot->pending_ids);
  snapshot->executing_scheduled_cycles = measurement.active ? measurement.record.scheduled_cycles : 0U;
  if (measurement.segment_open)
  {
    snapshot->executing_scheduled_cycles += now - measurement.segment_start_cycles;
  }
  audit_snapshot(&terminal.cutoff, now);
  if (terminal.failure.present)
    terminal.cutoff.used = terminal.failure.used;
}

void sporadic_runtime_finish(void)
{
  taskENTER_CRITICAL();
  stopping = true;
  timed_out = has_work() && time_reached_us(time_now_us(), drain_end_us);
  capture_live = false;
  const uint32_t now = cycle_counter_now();
  if (timed_out && !terminal.timeout_present)
  {
    terminal.timeout_present = 1U;
    terminal.timeout_cycles = now;
  }
  audit_snapshot(&terminal.final, now);
  if (terminal.failure.present)
    terminal.final.used = terminal.failure.used;
  terminal.end_present = 1U;
  taskEXIT_CRITICAL();
}

void sporadic_runtime_final_snapshot(BackgroundSnapshot *snapshot)
{
  taskENTER_CRITICAL();
  snapshot->counts = aperiodic_queue_snapshot(&queue, &snapshot->executing_id, snapshot->pending_ids);
  taskEXIT_CRITICAL();
}

void sporadic_runtime_switched_out(const void *task)
{
  if (handle == NULL || task != handle || !selected)
  {
    return;
  }
  switched_out_at = cycle_counter_now();
  switched_out = true;
  selected = false;
  trace_reset(TRACE_SERVER);
  trace_reset(TRACE_APERIODIC);
}

void sporadic_runtime_switched_in(const void *task)
{
  if (handle == NULL)
  {
    return;
  }
  if (switched_out && task != handle)
  {
    if (selected_measured)
    {
      stats.scheduled_cycles += switched_out_at - selected_at;
      stats.scheduled_window_cycles += in_window(selected_at, switched_out_at);
      selected_measured = false;
    }
    if (server.state == SPORADIC_RUNNING && stats.failure == 0U)
    {
      metrics_preempt(&measurement);
      if (settle(SERVER_PREEMPT, SPORADIC_STOP_PREEMPT, switched_out_at))
        ++stats.preemptions;
    }
  }
  if (task == handle)
  {
    if (!switched_out)
    {
      selected_at = cycle_counter_now();
      selected_measured = capture_live && stats.failure == 0U;
    }
    selected = true;
    if (stats.failure == 0U)
      trace_set(TRACE_SERVER);
  }
  switched_out = false;
}

uint32_t sporadic_runtime_irq_begin(void)
{
  return cycle_counter_now();
}

void sporadic_runtime_irq_end(uint32_t entry)
{
  if (selected && capture_live && stats.failure == 0U)
  {
    stats.tim2_cycles += cycle_counter_now() - entry;
  }
}

AperiodicQueueStats sporadic_runtime_counts(void) { return aperiodic_queue_stats(&queue); }
uint32_t sporadic_runtime_iterations(void) { return iterations; }
uint32_t sporadic_runtime_stack_words(void) { return uxTaskGetStackHighWaterMark(handle); }
const SporadicRuntimeStats *sporadic_runtime_stats(void) { return &stats; }
const SporadicServer *sporadic_runtime_policy(void) { return &server; }
bool sporadic_runtime_timed_out(void) { return timed_out; }

const SporadicEvent *sporadic_runtime_events(size_t *count)
{
  *count = event_count;
  return events;
}
const SporadicAuditTerminal *sporadic_runtime_terminal(void) { return &terminal; }
