#include "aperiodic_experiment.h"

#include "aperiodic_arrival.h"
#include "aperiodic_queue.h"
#include "FreeRTOS.h"
#include "task.h"
#include "telemetry_text.h"
#include "timebase.h"
#include "tim2_dispatch.h"
#include "uart_dma_tx.h"
#include "usart.h"
#include "workload_calibration.h"

#ifdef REALTIME_ARRIVAL_MIXED
#include "periodic_release.h"
#include "periodic_telemetry.h"
#include "rms_experiment.h"
#include "scheduler.h"
static const char profile[] = "profile=mixed\r\n";
static bool periodic_flushed;
#elif defined(REALTIME_ARRIVAL_SATURATION)
static const char profile[] = "profile=saturation\r\n";
#else
static const char profile[] = "profile=drain\r\n";
#endif

#include <string.h>

enum { TEST_DRAIN_BATCH = 16, REPORT_TIMEOUT_US = 100000, PERIODIC_CLOSE_TIMEOUT_US = 100000 };

static const AperiodicArrivalConfig config = {
  .model = REALTIME_ARRIVAL_MODEL,
  .interval_us = APERIODIC_INTERVAL_US,
  .seed = APERIODIC_DEFAULT_SEED,
  .burst_jobs = APERIODIC_BURST_JOBS,
  .burst_spacing_us = APERIODIC_BURST_SPACING_US,
  .burst_period_us = APERIODIC_BURST_PERIOD_US
};
static AperiodicQueue queue;
static uint32_t timestamps[APERIODIC_TRACE_JOBS];
static uint8_t outcomes[APERIODIC_TRACE_JOBS];
static AperiodicArrivalTrace arrival_trace;
static uint32_t budget_us;
static uint32_t iterations;
#ifndef REALTIME_ARRIVAL_SATURATION
static uint32_t last_removed_id;
#endif
static uint32_t fifo_errors;
static bool ready;
static char line[320];
static volatile uint32_t arrival_records_unsent;

static void boot_report(const char *text)
{
  (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text, (uint16_t)strlen(text), 50U);
}

void aperiodic_experiment_init(void)
{
  const TaskConfig *task = tasks_get_config(TASK_APERIODIC);
  if (task == NULL || task->type != TASK_EVENT_DRIVEN ||
      !aperiodic_trace_prepare(&arrival_trace, timestamps, outcomes, APERIODIC_TRACE_JOBS,
                               &config, APERIODIC_START_LEAD_US))
  {
    boot_report("Aperiodic experiment setup failed: invalid task or arrival trace.\r\n");
    return;
  }
  aperiodic_queue_init(&queue);
  arrival_records_unsent = APERIODIC_TRACE_JOBS;
  budget_us = task->execution_budget_us;
#ifdef REALTIME_ARRIVAL_MIXED
  rms_experiment_init();
  ready = workload_calibrate(budget_us, &iterations);
#else
  ready = workload_calibration_init() && workload_calibrate(budget_us, &iterations);
#endif
}

static bool pulse_high;

static void offer_job(uint32_t id, uint32_t scheduled_us, AperiodicArrivalSample *sample)
{
  if (!pulse_high)
  {
    trace_set(TRACE_ARRIVAL);
    pulse_high = true;
  }
  const AperiodicJob job = {
    .id = id, .scheduled_us = scheduled_us, .actual_us = time_now_us(),
    .budget_us = budget_us, .remaining_iterations = iterations
  };
  uint32_t pending;
  const bool admitted = aperiodic_queue_enqueue_from_isr(&queue, &job, &pending);
  sample->actual_us = job.actual_us;
  sample->occupancy = (uint8_t)pending;
  sample->status = admitted ? ARRIVAL_ADMITTED : ARRIVAL_REJECTED;
}

static bool service_arrivals(uint32_t now, BaseType_t *woken, uint32_t *next_us)
{
  (void)woken;
  const bool active = aperiodic_trace_service(&arrival_trace, now, offer_job, next_us);
  if (pulse_high)
  {
    trace_reset(TRACE_ARRIVAL);
    pulse_high = false;
  }
  return active;
}

static void drain_for_test(void)
{
#ifndef REALTIME_ARRIVAL_SATURATION
  AperiodicJob job;
  for (unsigned i = 0; i < TEST_DRAIN_BATCH && aperiodic_queue_dequeue(&queue, &job, APERIODIC_FOR_TEST); ++i)
  {
    if (job.id <= last_removed_id)
    {
      ++fifo_errors;
    }
    last_removed_id = job.id;
  }
#endif
}

static bool arrivals_finished(void)
{
  taskENTER_CRITICAL();
  const bool finished = arrival_trace.offered == arrival_trace.count;
  taskEXIT_CRITICAL();
  return finished;
}

static bool wait_for_tx(void)
{
  const uint32_t deadline = time_now_us() + REPORT_TIMEOUT_US;
  while (!uart_dma_tx_idle())
  {
    if (time_reached_us(time_now_us(), deadline))
    {
      return false;
    }
    vTaskDelay(1U);
  }
  return true;
}

/* Runs after the arrivals stop. Keep the DMA source valid until idle. */
static bool send_line(const char *text, unsigned records)
{
  uart_dma_tx_start(text, strlen(text), records);
  return wait_for_tx();
}

static bool send_values(const char *const keys[], const uint32_t values[], size_t count, unsigned records)
{
  char *out = line;
  for (size_t i = 0; i < count; ++i)
  {
    const size_t key_length = keys != NULL ? strlen(keys[i]) : 0U;
    if (sizeof line - (size_t)(out - line) < key_length + 14U)
    {
      return false;
    }
    if (keys != NULL)
    {
      memcpy(out, keys[i], key_length);
      out += key_length;
      *out++ = '=';
    }
    out = telemetry_append_u32(out, values[i]);
    *out++ = ',';
  }
  out[-1] = '\r';
  *out++ = '\n';
  *out = '\0';
  return send_line(line, records);
}

static bool report_setup(void)
{
  static const char *const keys[] = {
    "model", "interval_us", "seed", "burst_jobs", "burst_spacing_us", "burst_period_us",
    "budget_us", "iterations", "plan_jobs", "epoch_us"
  };
  const uint32_t values[] = {
    config.model, config.interval_us, config.seed, config.burst_jobs, config.burst_spacing_us,
    config.burst_period_us, budget_us, iterations, (uint32_t)arrival_trace.count, arrival_trace.epoch_us
  };
  return send_line("\r\nAperiodic telemetry v1\r\n", 0U) &&
         send_line(profile, 0U) && send_values(keys, values, sizeof values / sizeof values[0], 0U);
}

#ifdef REALTIME_ARRIVAL_MIXED
static bool report_periodic_status(void)
{
  const PeriodicReleaseStats periodic = periodic_release_stats();
  static const char *const keys[] = {
    "periodic_stale", "periodic_overruns", "periodic_unavailable", "periodic_deadline_misses",
    "periodic_buffer_drops", "periodic_active_at_stop", "periodic_flushed"
  };
  const uint32_t values[] = {
    periodic.stale_drops, periodic.active_overruns, periodic.unavailable_drops, periodic.deadline_misses,
    metrics_buffer_stats().dropped, scheduler_has_active_jobs(), periodic_flushed
  };
  return send_values(keys, values, sizeof values / sizeof values[0], 0U);
}
#endif

static bool report_outcomes(void)
{
  const AperiodicQueueStats counts = aperiodic_queue_stats(&queue);
  uint32_t late = 0U;
  uint32_t maximum_jitter = 0U;
  AperiodicArrivalGenerator generator;
  if (!aperiodic_arrival_init(&generator, &config))
  {
    return false;
  }
  for (size_t i = 0; i < arrival_trace.offered; ++i)
  {
    AperiodicArrivalSample sample;
    if (!aperiodic_trace_read(&arrival_trace, &generator, i, &sample))
    {
      return false;
    }
    const uint32_t jitter = sample.actual_us - (arrival_trace.epoch_us + sample.offset_us);
    late += jitter != 0U;
    if (jitter > maximum_jitter)
    {
      maximum_jitter = jitter;
    }
  }

  static const char *const keys[] = {
    "offered", "admitted", "rejected", "pending", "peak", "executing", "completed", "test_removed",
    "unoffered", "deferred_batches", "late", "max_jitter_us", "fifo_errors"
  };
  const uint32_t values[] = {
    counts.offered, counts.admitted, counts.rejected, counts.pending, counts.peak_pending,
    counts.executing, counts.completed, counts.removed_for_test,
    (uint32_t)(arrival_trace.count - arrival_trace.offered), arrival_trace.deferred_batches,
    late, maximum_jitter, fifo_errors
  };
  return send_values(keys, values, sizeof values / sizeof values[0], 0U);
}

static void report_capture(void)
{
  if (!report_setup() || !report_outcomes() ||
#ifdef REALTIME_ARRIVAL_MIXED
      !report_periodic_status() ||
#endif
      !send_line("job_id,scheduled_arrival_us,actual_arrival_us,jitter_us,queue_occupancy,status\r\n", 0U))
  {
    return;
  }

  const UartDmaTxStats before = uart_dma_tx_stats();
  arrival_records_unsent = (uint32_t)arrival_trace.offered;
  AperiodicArrivalGenerator generator;
  if (!aperiodic_arrival_init(&generator, &config))
  {
    return;
  }
  for (size_t i = 0; i < arrival_trace.offered; ++i)
  {
    AperiodicArrivalSample sample;
    if (!aperiodic_trace_read(&arrival_trace, &generator, i, &sample))
    {
      return;
    }
    const uint32_t scheduled_us = arrival_trace.epoch_us + sample.offset_us;
    const uint32_t values[] = {
      (uint32_t)(i + 1U), scheduled_us, sample.actual_us, sample.actual_us - scheduled_us,
      sample.occupancy, sample.status
    };
    if (!send_values(NULL, values, sizeof values / sizeof values[0], 1U))
    {
      return;
    }
    --arrival_records_unsent;
  }

  const UartDmaTxStats after = uart_dma_tx_stats();
  static const char *const keys[] = {
    "trace_storage_drops", "dma_errors", "arrival_records_unsent", "arrival_records_at_risk", "arrival_row_bytes"
  };
  const uint32_t values[] = {
    0U, after.errors, arrival_records_unsent, after.records_at_risk - before.records_at_risk, after.bytes - before.bytes
  };
  (void)send_values(keys, values, sizeof values / sizeof values[0], 0U);
}

static bool begin_capture(void)
{
  if (!ready)
  {
    return false;
  }
  Tim2EventSource sources[2];
  size_t count = 0U;
#ifdef REALTIME_ARRIVAL_MIXED
  if (!periodic_telemetry_init())
  {
    return false;
  }
  arrival_trace.epoch_us = time_now_us() + APERIODIC_START_LEAD_US;
  if (!rms_experiment_prepare_source(arrival_trace.epoch_us, &sources[count++]))
  {
    return false;
  }
#else
  if (!uart_dma_tx_init())
  {
    return false;
  }
  arrival_trace.epoch_us = time_now_us() + APERIODIC_START_LEAD_US;
#endif
  sources[count++] = (Tim2EventSource){ .first_us = arrival_trace.epoch_us, .service = service_arrivals };
  return tim2_dispatch_start(sources, count);
}

void aperiodic_experiment_run(void)
{
  vTaskPrioritySet(NULL, EXPERIMENT_REPORT_PRIORITY);
  if (begin_capture())
  {
    while (!arrivals_finished())
    {
      drain_for_test();
#ifdef REALTIME_ARRIVAL_MIXED
      (void)periodic_telemetry_poll(true);
#endif
      vTaskDelay(1U);
    }
#ifdef REALTIME_ARRIVAL_MIXED
    periodic_release_close();
    const uint32_t close_at = time_now_us() + PERIODIC_CLOSE_TIMEOUT_US;
    while (scheduler_has_active_jobs() && !time_reached_us(time_now_us(), close_at))
    {
      (void)periodic_telemetry_poll(false);
      vTaskDelay(1U);
    }
#endif
    tim2_dispatch_stop();
#ifndef REALTIME_ARRIVAL_SATURATION
    while (!aperiodic_queue_empty(&queue))
    {
      drain_for_test();
    }
#endif
#ifdef REALTIME_ARRIVAL_MIXED
    const uint32_t flush_by = time_now_us() + 4U * REPORT_TIMEOUT_US;
    while (!(periodic_flushed = periodic_telemetry_poll(false)) && !time_reached_us(time_now_us(), flush_by))
    {
      vTaskDelay(1U);
    }
#endif
    if (wait_for_tx())
    {
      report_capture();
    }
  }
  else
  {
    boot_report("Aperiodic experiment could not start.\r\n");
  }
  for (;;)
  {
    vTaskSuspend(NULL);
  }
}
