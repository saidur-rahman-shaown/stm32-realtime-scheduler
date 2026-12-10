#include "workload_calibration.h"

#include "cycle_counter.h"
#include "timebase.h"
#include "usart.h"
#include "workload.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum
{
  PROBE_ITERATIONS = 4096,
  MAX_ITERATIONS = 240000,
#ifdef REALTIME_PHASE8
  MAX_SAMPLE_CYCLES = 1980000,
#else
  MAX_SAMPLE_CYCLES = 1080000,
#endif
  OVERHEAD_SAMPLES = 16,
  SEARCH_SAMPLES = 5,
  SEARCH_PASSES = 8,
  REPORT_SAMPLES = 32
};

typedef struct
{
  uint32_t min;
  uint32_t max;
  double mean;
  double stddev;
} CycleStats;

static uint32_t overhead_cycles;
static uint32_t iteration_limit;
static double cycles_per_iteration;

static void report(const char *line)
{
  (void)HAL_UART_Transmit(&huart2, (const uint8_t *)line,
                          (uint16_t)strlen(line), 100U);
}

static __attribute__((noinline)) void empty_workload(uint32_t iterations)
{
  (void)iterations;
  __asm volatile ("" ::: "memory");
}

/* Use one call site for the workload and its empty measurement baseline. */
static __attribute__((noipa)) uint32_t measure(void (*run)(uint32_t), uint32_t iterations)
{
  const uint32_t original_mask = __get_PRIMASK();
  __disable_irq();
  const uint32_t start = cycle_counter_now();
  run(iterations);
  const uint32_t end = cycle_counter_now();
  __set_PRIMASK(original_mask);

  return cycle_counter_elapsed(start, end);
}

static bool collect(void (*run)(uint32_t), uint32_t iterations, uint32_t overhead, uint32_t samples,
                    CycleStats *stats)
{
  /* Warm the instruction path before collecting the isolated samples. */
  run(iterations);
  *stats = (CycleStats){.min = UINT32_MAX};
  double squared_deviations = 0.0;

  for (uint32_t count = 1; count <= samples; ++count)
  {
    const uint32_t raw = measure(run, iterations);
    if (raw <= overhead || raw > MAX_SAMPLE_CYCLES)
    {
      return false;
    }

    const uint32_t cycles = raw - overhead;
    if (cycles < stats->min)
    {
      stats->min = cycles;
    }
    if (cycles > stats->max)
    {
      stats->max = cycles;
    }

    const double delta = cycles - stats->mean;
    stats->mean += delta / count;
    squared_deviations += delta * (cycles - stats->mean);
  }

  stats->stddev = sqrt(squared_deviations / samples);
  return true;
}

static uint32_t round_iterations(double estimate, uint32_t limit)
{
  if (estimate < 1.0)
  {
    return 1U;
  }
  if (estimate >= limit)
  {
    return limit;
  }
  return (uint32_t)(estimate + 0.5);
}

static bool search_iterations(void (*run)(uint32_t), uint32_t target, double per_iteration,
                              uint32_t limit, uint32_t *best_count, CycleStats *stats)
{
  uint32_t iterations = round_iterations(target / per_iteration, limit);
  double best_error = MAX_SAMPLE_CYCLES;

  for (unsigned pass = 0; pass < SEARCH_PASSES; ++pass)
  {
    if (!collect(run, iterations, overhead_cycles, SEARCH_SAMPLES, stats))
    {
      return false;
    }

    const double error = fabs(stats->mean - target);
    if (error < best_error)
    {
      best_error = error;
      *best_count = iterations;
    }

    const uint32_t next = round_iterations(iterations * (target / stats->mean), limit);
    if (error <= target * 0.001 || next == iterations)
    {
      break;
    }
    iterations = next;
  }

  return collect(run, *best_count, overhead_cycles, REPORT_SAMPLES, stats);
}

static bool report_stats(uint32_t budget_us, uint32_t target, uint32_t iterations,
                         const CycleStats *stats)
{
  const double percent_error = (stats->mean - target) * 100.0 / target;
  const bool within_tolerance = fabs(percent_error) < 0.5;
  const unsigned long mean_milli = (unsigned long)(stats->mean * 1000.0 + 0.5);
  const unsigned long stddev_milli = (unsigned long)(stats->stddev * 1000.0 + 0.5);
  const unsigned long error_milli = (unsigned long)(fabs(percent_error) * 1000.0 + 0.5);
  char budget_ms[16];
  char line[128];

  if (budget_us % 1000U == 0U)
  {
    (void)snprintf(budget_ms, sizeof budget_ms, "%lu", (unsigned long)(budget_us / 1000U));
  }
  else
  {
    (void)snprintf(budget_ms, sizeof budget_ms, "%lu.%03lu",
                   (unsigned long)(budget_us / 1000U), (unsigned long)(budget_us % 1000U));
  }
  (void)snprintf(line, sizeof line, "%s,%lu,%lu,%lu,%lu.%03lu,%lu,%lu.%03lu,%c%lu.%03lu,%s\r\n",
                 budget_ms, (unsigned long)target,
                 (unsigned long)iterations, (unsigned long)stats->min,
                 mean_milli / 1000U, mean_milli % 1000U, (unsigned long)stats->max,
                 stddev_milli / 1000U, stddev_milli % 1000U, percent_error < 0.0 ? '-' : '+',
                 error_milli / 1000U, error_milli % 1000U,
                 within_tolerance ? "OK" : "OUT_OF_TOLERANCE");
  report(line);
  return within_tolerance;
}

bool workload_calibration_init(void)
{
  report("Workload calibration (" REALTIME_BUILD_TYPE ")\r\n");
  if (!cycle_counter_init())
  {
    report("Calibration failed: DWT CYCCNT did not advance.\r\n");
    return false;
  }

  const uint32_t wall_start = time_now_us();
  const uint32_t probe_cycles = measure(workload_run, PROBE_ITERATIONS);
  const uint32_t wall_us = time_elapsed_us(wall_start);
  char line[128];
  (void)snprintf(line, sizeof line, "DWT check: %lu cycles, %lu nominal us, TIM2 %lu us\r\n",
                 (unsigned long)probe_cycles, (unsigned long)(cycle_counter_to_us(probe_cycles) + 0.5),
                 (unsigned long)wall_us);
  report(line);

  uint32_t overhead = UINT32_MAX;
  for (unsigned i = 0; i < OVERHEAD_SAMPLES; ++i)
  {
    const uint32_t cycles = measure(empty_workload, 0U);
    if (cycles < overhead)
    {
      overhead = cycles;
    }
  }

  CycleStats stats;
  if (!collect(workload_run, PROBE_ITERATIONS, overhead, SEARCH_SAMPLES, &stats))
  {
    report("Calibration failed: invalid seed measurement.\r\n");
    return false;
  }

  overhead_cycles = overhead;
  cycles_per_iteration = stats.mean / PROBE_ITERATIONS;
  iteration_limit =
      round_iterations((MAX_SAMPLE_CYCLES - overhead) / cycles_per_iteration, MAX_ITERATIONS);
  (void)snprintf(line, sizeof line, "Harness overhead: %lu cycles. Final samples per budget: %u.\r\n",
                 (unsigned long)overhead, REPORT_SAMPLES);
  report(line);
  report("budget_ms,target_cycles,iterations,min_cycles,mean_cycles,max_cycles,stddev_cycles,error_pct,status\r\n");

  return true;
}

static bool calibrate(void (*run)(uint32_t), uint32_t budget_us, uint32_t *iterations)
{
  const uint64_t target = ((uint64_t)budget_us * SystemCoreClock + 500000U) / 1000000U;
  *iterations = 0U;
  if (iteration_limit == 0U || target == 0U || target >= MAX_SAMPLE_CYCLES - overhead_cycles)
  {
    report("Calibration failed: budget is outside the supported sample range.\r\n");
    return false;
  }

  CycleStats stats;
  double per_iteration = cycles_per_iteration;
  uint32_t limit = iteration_limit;
  if (run == workload_run_chunked)
  {
    report("Shared chunked workload calibration\r\n");
    if (!collect(run, PROBE_ITERATIONS, overhead_cycles, SEARCH_SAMPLES, &stats))
    {
      return false;
    }
    per_iteration = stats.mean / PROBE_ITERATIONS;
    limit = round_iterations((MAX_SAMPLE_CYCLES - overhead_cycles) / per_iteration, MAX_ITERATIONS);
  }
  uint32_t count = 0U;
  if (!search_iterations(run, (uint32_t)target, per_iteration, limit, &count, &stats))
  {
    report("Calibration failed: invalid sample.\r\n");
    return false;
  }
  if (!report_stats(budget_us, (uint32_t)target, count, &stats))
  {
    return false;
  }
  *iterations = count;
  return true;
}

bool workload_calibrate(uint32_t budget_us, uint32_t *iterations)
{
  return calibrate(workload_run, budget_us, iterations);
}

bool workload_calibrate_chunked(uint32_t budget_us, uint32_t *iterations)
{
  return calibrate(workload_run_chunked, budget_us, iterations);
}
