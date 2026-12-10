#ifndef METRICS_H
#define METRICS_H

#include "tasks.h"

#include <stdbool.h>

typedef struct
{
  uint32_t job_id;
  uint32_t scheduled_us;
  uint32_t actual_us;
  uint32_t relative_deadline_us;
  uint32_t offset_us;
  uint8_t queue_occupancy_at_arrival;
} JobRelease;

typedef enum
{
  JOB_COMPLETED,
  JOB_DEADLINE_PASSED
} JobEvent;

typedef struct
{
  TaskId task_id;
  uint32_t job_id;
  uint32_t scheduled_release_us;
  uint32_t release_us;
  uint32_t deadline_us;
  uint32_t first_start_us;
  uint32_t completion_us;
  uint32_t release_offset_us;
  uint32_t scheduled_cycles;
  uint32_t switch_ins;
  uint32_t preemptions;
  JobEvent event;
  bool deadline_missed;
  uint8_t queue_occupancy_at_arrival;
} JobMetrics;

typedef struct
{
  JobMetrics record;
  uint32_t segment_start_cycles;
  bool has_deadline;
  bool active;
  bool segment_open;
} JobMeasurement;

/* Start a measurement at the actual release. Call with scheduler access serialized. */
void metrics_release(JobMeasurement *job, TaskId id, const JobRelease *release);

/* Open a scheduled-in segment and record the first dispatch timestamp. */
void metrics_switch_in(JobMeasurement *job, uint32_t start_cycles, bool changed_task);

/* Close an open segment using an unsigned DWT delta. */
void metrics_switch_out(JobMeasurement *job, uint32_t end_cycles);

/* Record a switch from an unfinished job to a different task. */
void metrics_preempt(JobMeasurement *job);

/* Finish and enqueue a job. Call inside a FreeRTOS critical section. */
void metrics_complete(JobMeasurement *job, uint32_t end_us, uint32_t end_cycles);

/* Check a job in the timer ISR and return its next deadline alarm, if needed. */
bool metrics_check_deadline(JobMeasurement *job, uint32_t now, uint32_t *alarm_us);

/* Read the unique miss count in the timer ISR or with scheduler access serialized. */
uint32_t metrics_deadline_misses(void);

/* From a reporting task, pop the oldest job event, if available. */
bool metrics_pop(JobMetrics *record);

typedef struct
{
  uint32_t dropped;
  uint32_t peak_queued;
  uint32_t queued;
} MetricsBufferStats;

/* From a reporting task, snapshot the job-event buffer counters. */
MetricsBufferStats metrics_buffer_stats(void);

#endif
