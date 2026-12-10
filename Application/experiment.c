#include "experiment.h"

#include "experiment_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timebase.h"
#include "trace.h"

#if defined(REALTIME_PREEMPTION_EXPERIMENT) || defined(REALTIME_WORKLOAD_EXPERIMENT)
#include "usart.h"
#include <stdbool.h>
#include <string.h>

static bool ready;

static void report(const char *text)
{
  (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,
                          (uint16_t)strlen(text), REPORT_TX_TIMEOUT_MS);
}

static void wait_if_setup_failed(void)
{
  while (!ready)
  {
    vTaskSuspend(NULL);
  }
}
#endif

#if defined(REALTIME_BACKGROUND_EXPERIMENT) || defined(REALTIME_SPORADIC_EXPERIMENT)
#include "background_experiment.h"

void experiment_init(void)
{
  background_experiment_init();
}

void experiment_run(void)
{
  background_experiment_run();
}

#elif defined(REALTIME_APERIODIC_EXPERIMENT)
#include "aperiodic_experiment.h"

void experiment_init(void)
{
  aperiodic_experiment_init();
}

void experiment_run(void)
{
  aperiodic_experiment_run();
}

#elif defined(REALTIME_RMS_EXPERIMENT)
#include "rms_experiment.h"

void experiment_init(void)
{
  rms_experiment_init();
}

void experiment_run(void)
{
  rms_experiment_run();
}

#elif defined(REALTIME_PREEMPTION_EXPERIMENT)
#include "scheduler.h"
#include "telemetry_text.h"
#include "tim2_alarm.h"

_Static_assert(PREEMPTION_HIGH_PRIORITY > PREEMPTION_LOW_PRIORITY &&
               PREEMPTION_LOW_PRIORITY > EXPERIMENT_REPORT_PRIORITY,
               "The workers must outrank the reporter, and high must outrank low");

static volatile uint32_t next_release_us;
static volatile uint32_t release_errors;
static uint32_t frame;
static uint32_t low_release_us;
static bool high_is_next;
static uint32_t previous_uart_slack_us;
static uint32_t uart_window_errors;

/* TIM2 CC1 is an internal alarm. Its pin output stays disconnected. */
void TIM2_IRQHandler(void)
{
  tim2_alarm_acknowledge();
  const uint32_t scheduled_release_us = next_release_us;
  const uint32_t release_us = time_now_us();
  if ((int32_t)(release_us - scheduled_release_us) < 0)
  {
    return;
  }

  const bool high_release = high_is_next;
  BaseType_t higher_priority_woken = pdFALSE;
  TaskId task;
  uint32_t offset_us;
  uint32_t deadline_us;

  if (high_release)
  {
    trace_set(TRACE_ARRIVAL);
    task = PREEMPTION_HIGH_TASK;
    offset_us = release_us - low_release_us;
    deadline_us = scheduled_release_us + EXPERIMENT_FRAME_US - PREEMPTION_HIGH_OFFSET_US;
  }
  else
  {
    ++frame;
    low_release_us = release_us;
    task = PREEMPTION_LOW_TASK;
    offset_us = 0U;
    deadline_us = scheduled_release_us + PREEMPTION_HIGH_OFFSET_US;
  }

  const JobRelease release = { .job_id = frame, .scheduled_us = scheduled_release_us,
                               .actual_us = release_us, .offset_us = offset_us };
  high_is_next = !high_release;
  if (scheduler_release_from_isr(task, &release, &higher_priority_woken) != SCHEDULER_RELEASE_ACCEPTED)
  {
    ++release_errors;
  }
  const uint32_t now = time_now_us();
  if ((int32_t)(now - deadline_us) >= 0)
  {
    /* Resync after a late alarm, such as a debugger halt. */
    ++release_errors;
    high_is_next = false;
    deadline_us = now + PREEMPTION_START_LEAD_US;
  }
  next_release_us = deadline_us;
  tim2_alarm_arm(deadline_us);

  if (high_release)
  {
    trace_reset(TRACE_ARRIVAL);
  }
  portYIELD_FROM_ISR(higher_priority_woken);
}

static void report_job(const JobMetrics *job, uint32_t next_alarm_us)
{
  const uint32_t fields[] = {
    job->job_id, job->task_id + 1U, job->scheduled_release_us, job->release_us, job->release_offset_us,
    job->first_start_us, job->completion_us, job->first_start_us - job->release_us,
    job->completion_us - job->release_us, job->scheduled_cycles, job->preemptions,
    job->switch_ins, release_errors, metrics_buffer_stats().dropped, previous_uart_slack_us, uart_window_errors
  };
  enum { DECIMAL_DIGITS_PER_FIELD = 10 };
  static char line[sizeof fields / sizeof fields[0] * (DECIMAL_DIGITS_PER_FIELD + 1U) + 2U];
  char *out = line;
  for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
  {
    out = telemetry_append_u32(out, fields[i]);
    *out++ = ',';
  }
  /* Replace the last delimiter with a line ending. */
  out[-1] = '\r';
  *out++ = '\n';
  const HAL_StatusTypeDef status = HAL_UART_Transmit(&huart2, (const uint8_t *)line,
                                                    (uint16_t)(out - line), REPORT_TX_TIMEOUT_MS);
  /* HAL waits for the final stop bit before returning successfully. */
  const int32_t slack = (int32_t)(next_alarm_us - time_now_us());
  previous_uart_slack_us = slack > 0 ? (uint32_t)slack : 0U;
  if (status != HAL_OK || slack <= 0)
  {
    ++uart_window_errors;
  }
}

void experiment_init(void)
{
  const TaskConfig *low = tasks_get_config(PREEMPTION_LOW_TASK);
  const TaskConfig *high = tasks_get_config(PREEMPTION_HIGH_TASK);
  if (low == NULL || high == NULL || PREEMPTION_HIGH_OFFSET_US == 0 ||
      PREEMPTION_HIGH_OFFSET_US >= low->execution_budget_us ||
      (uint64_t)low->execution_budget_us + high->execution_budget_us >= EXPERIMENT_FRAME_US)
  {
    report("Invalid preemption experiment budgets or release offset.\r\n");
    return;
  }

  ready = scheduler_init() &&
          scheduler_register_task(PREEMPTION_LOW_TASK, PREEMPTION_LOW_PRIORITY) &&
          scheduler_register_task(PREEMPTION_HIGH_TASK, PREEMPTION_HIGH_PRIORITY);
  report(ready ? "Preemption experiment ready.\r\n" : "Preemption experiment could not start.\r\n");
}

void experiment_run(void)
{
  wait_if_setup_failed();
  vTaskPrioritySet(NULL, EXPERIMENT_REPORT_PRIORITY);
  if (!scheduler_start())
  {
    report("Scheduler release setup failed.\r\n");
    ready = false;
    wait_if_setup_failed();
  }

  report("frame,task,scheduled_release_us,release_us,release_offset_us,first_start_us,completion_us,");
  report("start_latency_us,response_us,scheduled_cycles,preemptions,switch_ins,release_errors,"
         "dropped_records,previous_uart_slack_us,uart_window_errors\r\n");
  const uint32_t first_release_us = time_now_us() + PREEMPTION_START_LEAD_US;
  next_release_us = first_release_us;
  tim2_alarm_start(first_release_us);

  for (;;)
  {
    const uint32_t alarm_us = next_release_us;
    JobMetrics job;
    if (!scheduler_has_active_jobs() &&
        (int32_t)(alarm_us - time_now_us()) >= REPORT_WINDOW_US &&
        metrics_pop(&job))
    {
      report_job(&job, alarm_us);
    }
    else
    {
      vTaskDelay(pdMS_TO_TICKS(REPORT_POLL_MS));
    }
  }
}

#elif defined(REALTIME_WORKLOAD_EXPERIMENT)
#include "workload_calibration.h"

static const TaskId workload_order[] = {TASK_1, TASK_2, TASK_3, TASK_APERIODIC};
static uint32_t iteration_counts[sizeof workload_order / sizeof workload_order[0]];

void experiment_init(void)
{
  if (!workload_calibration_init())
  {
    return;
  }

  for (size_t i = 0; i < sizeof workload_order / sizeof workload_order[0]; ++i)
  {
    const TaskConfig *task = tasks_get_config(workload_order[i]);
    if (!workload_calibrate(task->execution_budget_us, &iteration_counts[i]))
    {
      return;
    }
  }
  ready = true;
  report("Calibration complete. Starting GPIO workload experiment.\r\n");
}

void experiment_run(void)
{
  wait_if_setup_failed();
  TickType_t frame_start = xTaskGetTickCount();
  for (;;)
  {
    for (size_t i = 0; i < sizeof workload_order / sizeof workload_order[0]; ++i)
    {
      const TaskConfig *task = tasks_get_config(workload_order[i]);
      trace_set(task->trace_channel);
      tasks_execute(iteration_counts[i]);
      trace_reset(task->trace_channel);
    }
    vTaskDelayUntil(&frame_start, pdMS_TO_TICKS(EXPERIMENT_FRAME_US / 1000U));
  }
}

#else
void experiment_init(void)
{
  /* CubeMX has already initialized the trace GPIOs and TIM2. */
}

void experiment_run(void)
{
  for (;;)
  {
    for (TraceChannel channel = TRACE_TASK1; channel < TRACE_CHANNEL_COUNT; ++channel)
    {
      trace_set(channel);
      delay_us(WIRING_PULSE_US);
      trace_reset(channel);
    }
    vTaskDelay(pdMS_TO_TICKS(WIRING_GAP_MS));
  }
}
#endif
