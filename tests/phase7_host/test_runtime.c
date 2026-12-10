#include "sporadic_runtime.h"

#include "cycle_counter.h"
#include "task.h"
#include "timebase.h"
#include "workload.h"

#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

enum { ITERATIONS = 20 * WORKLOAD_CHUNK_ITERATIONS };
uint32_t SystemCoreClock = 180000000U;
static const uint32_t base_cycles = UINT32_MAX - 65535u;
static const uint32_t base_us = UINT32_MAX - 399u;
static uint32_t elapsed;
static uint32_t next_alarm;
static uint32_t cutoff_us;
static uint32_t notifications;
static unsigned critical;
static unsigned chunks;
static unsigned preempt_on_chunk;
static uint32_t chunk_cost = 20000;
static bool fault_after_trace;
static bool irq_pending;
static bool alarm_set;
static bool cutoff_done;
static bool inject_before_wait;
static bool ch4, ch7;
static TaskHandle_t handle;
static void (*entry)(void *);
static jmp_buf worker_wait;
static BackgroundSnapshot boundary;
static StaticTask_t higher_task;

uint32_t cycle_counter_now(void)
{
  if (ch7)
  {
    if (fault_after_trace)
    {
      elapsed += chunk_cost;
      ++chunks;
    }
    fault_after_trace = !fault_after_trace;
  }
  return base_cycles + elapsed++;
}
uint32_t time_now_us(void) { return base_us + elapsed / SPORADIC_CYCLES_PER_US; }
uint32_t cycle_counter_elapsed(uint32_t start, uint32_t end) { return end - start; }
bool workload_calibrate_chunked(uint32_t budget, uint32_t *iterations)
{
  assert(budget == 2000);
  *iterations = ITERATIONS;
  return true;
}

static void service(void)
{
  assert(critical == 0);
  const uint32_t now = time_now_us();
  const uint32_t stamp = sporadic_runtime_irq_begin();
  BaseType_t woken = pdFALSE;
  irq_pending = false;
  if (!cutoff_done && time_reached_us(now, cutoff_us))
  {
    sporadic_runtime_cutoff(&boundary, cycle_counter_now());
    cutoff_done = true;
  }
  alarm_set = sporadic_runtime_service(now, &woken, &next_alarm);
  sporadic_runtime_irq_end(stamp);
}

static void advance(uint32_t cycles)
{
  elapsed += cycles;
  service();
}

static void offer(unsigned id)
{
  BaseType_t woken = pdFALSE;
  uint32_t pending;
  assert(sporadic_runtime_offer_from_isr(id, time_now_us(), time_now_us(), &pending, &woken));
  assert(pending > 0 && !woken);
  service();
}

TaskHandle_t xTaskCreateStatic(void (*start)(void *), const char *name, uint32_t size, void *arg,
                               UBaseType_t priority, StackType_t *stack, StaticTask_t *tcb)
{
  (void)name;
  (void)arg;
  (void)stack;
  assert(priority == 10 && size == SPORADIC_STACK_WORDS);
  handle = tcb;
  entry = start;
  return tcb;
}

void tim2_dispatch_request_service_serialized(void) { irq_pending = true; }
void test_enter_critical(void) { ++critical; }
void test_exit_critical(void)
{
  assert(critical != 0);
  if (--critical != 0 || entry == NULL)
  {
    return;
  }
  if (cutoff_us != 0U && (irq_pending || (alarm_set && time_reached_us(time_now_us(), next_alarm))))
  {
    service();
  }
  if (preempt_on_chunk != 0U && chunks == preempt_on_chunk && ch4)
  {
    preempt_on_chunk = 0;
    uint32_t activation = sporadic_runtime_policy()->dispatch_at;
    sporadic_runtime_switched_out(handle);
    sporadic_runtime_switched_in(&higher_task);
    assert(!ch4 && !ch7);
    /* The preempted grant's refill becomes due during the next grant. */
    elapsed = (uint32_t)(activation - base_cycles) + 1800000U - 30000U;
    service();
    sporadic_runtime_switched_in(handle);
  }
}

void trace_set(TraceChannel signal)
{
  if (signal == TRACE_SERVER)
    ch4 = true;
  if (signal == TRACE_APERIODIC)
  {
    assert(ch4 && critical != 0U && sporadic_runtime_policy()->state == SPORADIC_RUNNING);
    ch7 = true;
  }
}

void trace_reset(TraceChannel signal)
{
  if (signal == TRACE_SERVER)
    ch4 = false;
  if (signal == TRACE_APERIODIC && ch7)
    ch7 = false;
}

void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken)
{
  assert(task == handle && critical == 0);
  ++notifications;
  *woken = pdTRUE;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, uint32_t timeout)
{
  assert(clear == pdTRUE && timeout == portMAX_DELAY && critical == 0);
  if (inject_before_wait && notifications == 0)
  {
    inject_before_wait = false;
    offer(1);
  }
  if (notifications != 0)
  {
    notifications = 0;
    return 1;
  }
  sporadic_runtime_switched_out(handle);
  sporadic_runtime_switched_in(&higher_task);
  longjmp(worker_wait, 1);
}

UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task) { assert(task == handle); return 200; }

static void run(void)
{
  if (setjmp(worker_wait) == 0)
  {
    sporadic_runtime_switched_in(handle);
    entry(NULL);
    assert(0);
  }
  assert(!ch4 && !ch7 && critical == 0);
}

/* DWT advances by the modeled chunk cost between trace set and its next read.
 * The real workload still updates and validates index and accumulator. */
static void install_chunk_clock(uint32_t cost)
{
  chunk_cost = cost;
  fault_after_trace = false;
}

int main(int argc, char **argv)
{
  const bool overrun = argc > 1 && strcmp(argv[1], "overrun") == 0;
  const bool audit = argc > 1 && strcmp(argv[1], "audit") == 0;
  assert(sporadic_runtime_init(2000));
  const uint32_t epoch = base_us + 20U;
  cutoff_us = epoch + 28000U;
  sporadic_runtime_start(epoch, cutoff_us, cutoff_us + 10000U);
  advance(20U * SPORADIC_CYCLES_PER_US);
  install_chunk_clock(overrun ? 400000U : 20000U);
  inject_before_wait = true;
  run();
#if SPORADIC_EVENT_CAPACITY == 1
  if (!overrun)
  {
    const SporadicAuditSnapshot failure = sporadic_runtime_terminal()->failure;
    assert(failure.present && failure.steps > 0 && failure.remaining < ITERATIONS);
    assert(sporadic_runtime_stats()->log_dropped == 1);
    advance(28000U * SPORADIC_CYCLES_PER_US);
    assert(boundary.executing_scheduled_cycles == failure.job_cycles);
    advance(10000U * SPORADIC_CYCLES_PER_US);
    sporadic_runtime_finish();
    const SporadicAuditTerminal *terminal = sporadic_runtime_terminal();
    assert(terminal->end_present && terminal->timeout_present && terminal->final.present);
    assert(terminal->final.used == failure.used && terminal->final.remaining == failure.remaining);
    return 0;
  }
#endif
  if (overrun)
  {
    assert(sporadic_runtime_stats()->overruns == 1 && sporadic_runtime_stats()->failure != 0);
    assert(sporadic_runtime_policy()->total_executed == 0 && sporadic_runtime_policy()->replenishments.count == 0);
    assert(chunks == 1 && sporadic_runtime_counts().completed == 0);
    const SporadicAuditSnapshot failure = sporadic_runtime_terminal()->failure;
    assert(failure.present && failure.remaining == ITERATIONS - WORKLOAD_CHUNK_ITERATIONS);
    advance(28000U * SPORADIC_CYCLES_PER_US);
    assert(boundary.executing_scheduled_cycles == failure.job_cycles);
    puts("Overrun parks the server without crediting uncharged execution");
    return 0;
  }

  assert(sporadic_runtime_policy()->available_budget <= SPORADIC_MIN_GRANT);
  assert(sporadic_runtime_counts().executing == 1 && sporadic_runtime_stats()->suspensions == 1);
  assert(sporadic_runtime_stats()->preemptions == 0 && sporadic_runtime_stats()->unusable_grants == 1);
  assert(sporadic_runtime_stats()->max_alarm_to_stop_cycles > 0);
  offer(2);
  assert(notifications == 0 && sporadic_runtime_counts().pending == 1);
  uint32_t due;
  assert(sporadic_server_next_replenishment(sporadic_runtime_policy(), &due));
  elapsed = due - base_cycles;
  /* Simulate simultaneous readiness of a periodic task, a new arrival and a
   * replenishment. The callback publishes at most one server wake, while the
   * higher-priority task takes the CPU first. */
  offer(3);
  assert(notifications == 1 && sporadic_runtime_counts().pending == 2 && !ch4);
  preempt_on_chunk = chunks + 1;
  run();
  assert(sporadic_runtime_stats()->preemptions == 1);
  assert(sporadic_runtime_counts().completed == 1);
  assert(sporadic_runtime_counts().executing == 1);
  assert(notifications == 0 && sporadic_runtime_policy()->replenishments.pending_budget != 0);
  uint32_t remaining_us = cutoff_us - time_now_us();
  assert(remaining_us < 28000U);
  advance(remaining_us * SPORADIC_CYCLES_PER_US);
  assert(cutoff_done && boundary.counts.executing == 1 && boundary.counts.pending == 1);
  assert(boundary.pending_ids[0] == 3 && sporadic_runtime_policy()->replenishments.pending_budget != 0);
  advance(10000U * SPORADIC_CYCLES_PER_US);
  assert(sporadic_runtime_timed_out());
  sporadic_runtime_finish();
  const SporadicRuntimeStats *stats = sporadic_runtime_stats();
  assert(stats->overruns == 0 && stats->failure == 0 && stats->log_dropped == 0);
  const SporadicAuditTerminal *terminal = sporadic_runtime_terminal();
  assert(terminal->cutoff.present && terminal->final.present && terminal->end_present && terminal->timeout_present);
  size_t count;
  const SporadicEvent *log = sporadic_runtime_events(&count);
  if (audit)
  {
    for (size_t i = 0; i < count; ++i)
      printf("%lu,%lu\n", (unsigned long)log[i].cycles, (unsigned long)log[i].payload);
  }
  return 0;
}
