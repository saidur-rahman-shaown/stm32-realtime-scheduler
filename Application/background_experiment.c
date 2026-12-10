#include "background_experiment.h"

#include "aperiodic_arrival.h"
#include "cycle_counter.h"
#include "experiment_config.h"
#include "mixed_config.h"
#include "periodic_release.h"
#include "periodic_telemetry.h"
#include "rms_experiment.h"
#include "scheduler.h"
#include "scheduler_background.h"
#include "timebase.h"
#include "uart_dma_tx.h"
#include "usart.h"

#include <stdio.h>
#include <string.h>

enum { REPORT_TIMEOUT_US = 100000 };
#ifdef REALTIME_SPORADIC_EXPERIMENT
#include "sporadic_experiment.h"
#include "sporadic_runtime.h"
#define aperiodic_worker_init sporadic_experiment_init
#define aperiodic_worker_offer sporadic_runtime_offer_from_isr
#define aperiodic_worker_snapshot sporadic_runtime_cutoff
#define aperiodic_worker_counts sporadic_runtime_counts
#define aperiodic_worker_iterations sporadic_runtime_iterations
#ifdef REALTIME_PHASE8
static const uint32_t duration_us = MIXED_DURATION_US;
#else
static const uint32_t duration_us = 1000000U;
#endif
#else
#define aperiodic_worker_init scheduler_background_init
#define aperiodic_worker_offer scheduler_background_offer_from_isr
#define aperiodic_worker_snapshot scheduler_background_snapshot_from_isr
#define aperiodic_worker_counts scheduler_background_stats
#define aperiodic_worker_iterations scheduler_background_iterations
#ifdef REALTIME_PHASE8
static const uint32_t duration_us = MIXED_DURATION_US;
#else
static const uint32_t duration_us = REALTIME_BACKGROUND_DURATION_US;
#endif
#endif
static const AperiodicArrivalConfig config = {
  .model = REALTIME_ARRIVAL_MODEL, .interval_us = MIXED_INTERVAL_US,
  .seed = MIXED_SEED, .burst_jobs = MIXED_BURST_JOBS,
  .burst_spacing_us = MIXED_BURST_SPACING_US, .burst_period_us = MIXED_BURST_PERIOD_US
};

static uint32_t timestamps[APERIODIC_TRACE_JOBS];
static uint8_t outcomes[APERIODIC_TRACE_JOBS];
static AperiodicArrivalTrace arrivals;
static BackgroundSnapshot boundary;
static uint32_t cutoff_us;
static uint32_t cutoff_observed_us;
static uint32_t periodic_unoffered;
static uint32_t record_bound;
static volatile bool stopped;
static bool ready;
static bool arrival_marker;
static char line[384];
static volatile uint32_t arrival_rows_unsent;
#if defined(REALTIME_PHASE8) && !defined(REALTIME_SPORADIC_EXPERIMENT)
static volatile bool drain_stopped;
static BackgroundSnapshot final_background;
#endif

static bool capture_fits(void)
{
#ifdef REALTIME_SPORADIC_EXPERIMENT
  if (arrivals.count > SPORADIC_EXTRA_MAX)
    return false;
#endif
  uint64_t required = arrivals.count;
  for (unsigned id = 0; id < TASK_COUNT; ++id)
  {
    const TaskConfig *task = tasks_get_config((TaskId)id);
    if (task != NULL && task->type == TASK_PERIODIC && task->initial_release_offset_us < duration_us)
    {
      if (task->period_us == 0U)
      {
        return false;
      }
      /* Allow one completion and one overdue snapshot per release. */
      required += 2ULL * (1U + (duration_us - task->initial_release_offset_us - 1U) / task->period_us);
    }
  }
  if (required > METRICS_BUFFER_CAPACITY)
  {
    return false;
  }
  record_bound = (uint32_t)required;
  return true;
}

void background_experiment_init(void)
{
  if (duration_us > INT32_MAX - APERIODIC_START_LEAD_US ||
      !aperiodic_trace_prepare_window(&arrivals, timestamps, outcomes, APERIODIC_TRACE_JOBS, &config, duration_us) ||
      !capture_fits())
  {
    return;
  }
  rms_experiment_init();
  ready = aperiodic_worker_init();
}

static bool service_cutoff(uint32_t now, BaseType_t *woken, uint32_t *next_us)
{
  (void)woken;
  if (stopped)
  {
#if defined(REALTIME_PHASE8) && !defined(REALTIME_SPORADIC_EXPERIMENT)
    *next_us = cutoff_us + MIXED_DRAIN_US;
    if (!time_reached_us(now, *next_us))
      return true;
    scheduler_background_stop_from_isr();
    drain_stopped = true;
#endif
    return false;
  }
  if (!time_reached_us(now, cutoff_us))
  {
    *next_us = cutoff_us;
    return true;
  }
  cutoff_observed_us = now;
  const uint32_t cutoff_cycles = cycle_counter_now();
  periodic_unoffered = periodic_release_close_at_from_isr(cutoff_us);
  aperiodic_worker_snapshot(&boundary, cutoff_cycles);
  stopped = true;
#if defined(REALTIME_PHASE8) && !defined(REALTIME_SPORADIC_EXPERIMENT)
  *next_us = cutoff_us + MIXED_DRAIN_US;
  return true;
#endif
  return false;
}

/* Notifications from this batch share FreeRTOS's eventual ISR-exit yield. */
static BaseType_t arrival_woken;

static void offer(uint32_t id, uint32_t scheduled, AperiodicArrivalSample *sample)
{
  if (!arrival_marker)
  {
    trace_set(TRACE_ARRIVAL);
    arrival_marker = true;
  }
  uint32_t pending;
  const bool admitted = aperiodic_worker_offer(id, scheduled, sample->actual_us, &pending, &arrival_woken);
  sample->occupancy = (uint8_t)pending;
  sample->status = admitted ? ARRIVAL_ADMITTED : ARRIVAL_REJECTED;
}

static bool service_arrivals(uint32_t now, BaseType_t *woken, uint32_t *next_us)
{
  if (stopped)
  {
    return false;
  }
  arrival_woken = *woken;
  const bool has_next = aperiodic_trace_service(&arrivals, now, offer, next_us);
  if (arrival_marker)
  {
    trace_reset(TRACE_ARRIVAL);
    arrival_marker = false;
  }
  *woken = arrival_woken;
  return has_next;
}

static bool drained(void)
{
  const AperiodicQueueStats counts = aperiodic_worker_counts();
  return counts.pending == 0U && counts.executing == 0U && !scheduler_has_active_jobs();
}

static bool wait_dma(void)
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

static bool send(const char *text, unsigned records)
{
  /* The same SRAM buffer holds numeric rows and literal headers. */
  const size_t length = strlen(text);
  if (length >= sizeof line)
  {
    return false;
  }
  if (text != line)
  {
    memcpy(line, text, length);
  }
  uart_dma_tx_start(line, length, records);
  return wait_dma();
}

static bool report_boundary(uint32_t drain_observed_us)
{
  if (!send("\r\nBackground results v1\r\n", 0U))
  {
    return false;
  }
  snprintf(line, sizeof line,
           "epoch_us=%lu,cutoff_us=%lu,cutoff_observed_us=%lu,drain_observed_us=%lu,model=%u,interval_us=%lu,seed=%lu,burst_jobs=%lu,burst_spacing_us=%lu,burst_period_us=%lu,iterations=%lu\r\n",
           (unsigned long)arrivals.epoch_us, (unsigned long)cutoff_us, (unsigned long)cutoff_observed_us,
           (unsigned long)drain_observed_us, (unsigned)config.model, (unsigned long)config.interval_us,
           (unsigned long)config.seed, (unsigned long)config.burst_jobs, (unsigned long)config.burst_spacing_us,
           (unsigned long)config.burst_period_us, (unsigned long)aperiodic_worker_iterations());
  if (!send(line, 0U))
  {
    return false;
  }
  const AperiodicQueueStats final = aperiodic_worker_counts();
  snprintf(line, sizeof line,
           "planned=%lu,offered=%lu,admitted=%lu,rejected=%lu,completed_at_cutoff=%lu,pending_at_cutoff=%lu,executing_at_cutoff=%lu,executing_id=%lu,executing_cycles_at_cutoff=%lu,completed_final=%lu,peak_pending=%lu,cancelled=0,deferred_batches=%lu\r\n",
           (unsigned long)arrivals.count, (unsigned long)boundary.counts.offered,
           (unsigned long)boundary.counts.admitted, (unsigned long)boundary.counts.rejected,
           (unsigned long)boundary.counts.completed, (unsigned long)boundary.counts.pending,
           (unsigned long)boundary.counts.executing, (unsigned long)boundary.executing_id,
           (unsigned long)boundary.executing_scheduled_cycles,
           (unsigned long)final.completed, (unsigned long)final.peak_pending,
           (unsigned long)arrivals.deferred_batches);
  if (!send(line, 0U))
  {
    return false;
  }
  for (uint32_t i = 0; i < boundary.counts.pending; ++i)
  {
    snprintf(line, sizeof line, "pending_id=%lu\r\n", (unsigned long)boundary.pending_ids[i]);
    if (!send(line, 0U))
    {
      return false;
    }
  }
#if defined(REALTIME_PHASE8) && !defined(REALTIME_SPORADIC_EXPERIMENT)
  for (uint32_t i = 0; i < final_background.counts.pending; ++i)
  {
    snprintf(line, sizeof line, "unfinished_id=%lu\r\n", (unsigned long)final_background.pending_ids[i]);
    if (!send(line, 0U))
      return false;
  }
#endif
#ifdef REALTIME_PHASE8
  unsigned long background_words = 0U;
#ifndef REALTIME_SPORADIC_EXPERIMENT
  background_words = scheduler_background_stack_words();
#endif
  snprintf(line, sizeof line,
           "background_stack_words=%lu,reporter_stack_words=%lu,heap_min=%lu,task1_stack_words=%lu,task2_stack_words=%lu,task3_stack_words=%lu\r\n",
           background_words, (unsigned long)uxTaskGetStackHighWaterMark(NULL),
           (unsigned long)xPortGetMinimumEverFreeHeapSize(),
           (unsigned long)uxTaskGetStackHighWaterMark(scheduler_get_runtime(TASK_1)->handle),
           (unsigned long)uxTaskGetStackHighWaterMark(scheduler_get_runtime(TASK_2)->handle),
           (unsigned long)uxTaskGetStackHighWaterMark(scheduler_get_runtime(TASK_3)->handle));
  if (!send(line, 0U))
    return false;
#endif
  return true;
}

static void report_results(uint32_t drain_observed_us)
{
  const uint32_t flush_limit = time_now_us() + 8000000U;
  while (!periodic_telemetry_poll(false) && !time_reached_us(time_now_us(), flush_limit))
  {
    vTaskDelay(1U);
  }
  arrival_rows_unsent = (uint32_t)arrivals.offered;
  if (!wait_dma() || !report_boundary(drain_observed_us) ||
      !send("job_id,scheduled_arrival_us,actual_arrival_us,jitter_us,occupancy,status\r\n", 0U))
  {
    return;
  }
  AperiodicArrivalGenerator generator;
  if (!aperiodic_arrival_init(&generator, &config))
  {
    return;
  }
  for (size_t i = 0; i < arrivals.offered; ++i)
  {
    AperiodicArrivalSample sample;
    if (!aperiodic_trace_read(&arrivals, &generator, i, &sample))
    {
      return;
    }
    const uint32_t scheduled = arrivals.epoch_us + sample.offset_us;
    snprintf(line, sizeof line, "%lu,%lu,%lu,%lu,%u,%u\r\n", (unsigned long)(i + 1U),
             (unsigned long)scheduled, (unsigned long)sample.actual_us,
             (unsigned long)(sample.actual_us - scheduled), (unsigned)sample.occupancy, (unsigned)sample.status);
    if (!send(line, 1U))
    {
      return;
    }
    --arrival_rows_unsent;
  }

  const MetricsBufferStats buffer = metrics_buffer_stats();
  const UartDmaTxStats tx = uart_dma_tx_stats();
  const PeriodicReleaseStats periodic = periodic_release_stats();
  snprintf(line, sizeof line,
           "record_bound=%lu,metrics_peak=%lu,metrics_dropped=%lu,metrics_unsent=%lu,arrival_unsent=%lu,dma_errors=%lu,dma_rows_at_risk=%lu,periodic_misses=%lu,periodic_stale=%lu,periodic_overruns=%lu,periodic_unavailable=%lu,periodic_unoffered=%lu\r\n",
           (unsigned long)record_bound, (unsigned long)buffer.peak_queued, (unsigned long)buffer.dropped,
           (unsigned long)buffer.queued, (unsigned long)arrival_rows_unsent, (unsigned long)tx.errors,
           (unsigned long)tx.records_at_risk, (unsigned long)periodic.deadline_misses,
           (unsigned long)periodic.stale_drops, (unsigned long)periodic.active_overruns,
           (unsigned long)periodic.unavailable_drops, (unsigned long)periodic_unoffered);
  if (send(line, 0U))
  {
#ifdef REALTIME_SPORADIC_EXPERIMENT
    sporadic_experiment_report(line, sizeof line, send);
#endif
  }
}

static bool start_capture(void)
{
#ifdef REALTIME_PHASE8
  static const uint8_t identity[] = "Phase 8 experiment=" MIXED_ID "\r\n";
  if (HAL_UART_Transmit(&huart2, identity, sizeof identity - 1U, 50U) != HAL_OK)
    return false;
#endif
  if (!ready || !periodic_telemetry_init())
  {
    return false;
  }
  arrivals.epoch_us = time_now_us() + APERIODIC_START_LEAD_US;
  cutoff_us = arrivals.epoch_us + duration_us;
  Tim2EventSource sources[] = {
    { .first_us = cutoff_us, .service = service_cutoff }, {0},
    { .first_us = arrivals.epoch_us, .service = service_arrivals }
#ifdef REALTIME_SPORADIC_EXPERIMENT
    , {0}
#endif
  };
  if (!rms_experiment_prepare_source(arrivals.epoch_us, &sources[1]))
  {
    return false;
  }
  periodic_release_set_cutoff(cutoff_us);
#ifdef REALTIME_SPORADIC_EXPERIMENT
  sources[3] = sporadic_experiment_prepare(arrivals.epoch_us, cutoff_us);
#endif
  return tim2_dispatch_start(sources, sizeof sources / sizeof sources[0]);
}

void background_experiment_run(void)
{
  vTaskPrioritySet(NULL, EXPERIMENT_REPORT_PRIORITY);
  if (start_capture())
  {
    while (!stopped || (!drained()
#ifdef REALTIME_SPORADIC_EXPERIMENT
           && !sporadic_experiment_drain_expired(time_now_us())
#elif defined(REALTIME_PHASE8)
           && !drain_stopped
#endif
           ))
    {
      vTaskDelay(1U);
    }
    const uint32_t drain_observed_us = time_now_us();
#ifdef REALTIME_SPORADIC_EXPERIMENT
    tim2_dispatch_stop();
    sporadic_runtime_finish();
#elif defined(REALTIME_PHASE8)
    tim2_dispatch_stop();
    taskENTER_CRITICAL();
    scheduler_background_snapshot_from_isr(&final_background, cycle_counter_now());
    taskEXIT_CRITICAL();
#else
    tim2_dispatch_request_service();
    while (tim2_dispatch_running())
    {
      vTaskDelay(1U);
    }
#endif
    report_results(drain_observed_us);
  }
  else
  {
#ifdef REALTIME_SPORADIC_EXPERIMENT
    static const uint8_t error[] = "Mixed experiment setup failed: calibration, task set, or capture bounds.\r\n";
#else
    static const uint8_t error[] = "Background setup failed: calibration, task set, or capture bounds.\r\n";
#endif
    (void)HAL_UART_Transmit(&huart2, error, sizeof error - 1U, 100U);
  }
  for (;;)
  {
    vTaskSuspend(NULL);
  }
}
