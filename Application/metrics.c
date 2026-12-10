#include "metrics.h"

#include "experiment_config.h"
#include "cycle_counter.h"
#include "timebase.h"
#include "FreeRTOS.h"
#include "task.h"

static JobMetrics completed[METRICS_BUFFER_CAPACITY];
static uint32_t written;
static uint32_t consumed;
static uint32_t dropped;
static uint32_t peak_queued;
static uint32_t deadline_misses;

void metrics_release(JobMeasurement *job, TaskId id, const JobRelease *release)
{
  *job = (JobMeasurement){
    .record = {
      .task_id = id,
      .job_id = release->job_id,
      .scheduled_release_us = release->scheduled_us,
      .release_us = release->actual_us,
      .deadline_us = release->scheduled_us + release->relative_deadline_us,
      .release_offset_us = release->offset_us,
      .queue_occupancy_at_arrival = release->queue_occupancy_at_arrival
    },
    .has_deadline = release->relative_deadline_us != 0U,
    .active = true
  };
}

void metrics_switch_in(JobMeasurement *job, uint32_t start_cycles, bool changed_task)
{
  if (job->record.switch_ins == 0U)
  {
    job->record.first_start_us = time_now_us();
    job->record.switch_ins = 1U;
  }
  else if (changed_task)
  {
    ++job->record.switch_ins;
  }

  job->segment_start_cycles = start_cycles;
  job->segment_open = true;
}

void metrics_switch_out(JobMeasurement *job, uint32_t end_cycles)
{
  if (job->segment_open)
  {
    job->record.scheduled_cycles += cycle_counter_elapsed(job->segment_start_cycles, end_cycles);
    job->segment_open = false;
  }
}

void metrics_preempt(JobMeasurement *job)
{
  ++job->record.preemptions;
}

static void enqueue(const JobMetrics *record)
{
  if (written - consumed == METRICS_BUFFER_CAPACITY)
  {
    ++dropped;
    return;
  }
  completed[written % METRICS_BUFFER_CAPACITY] = *record;
  ++written;
  if (written - consumed > peak_queued)
  {
    peak_queued = written - consumed;
  }
}

static void mark_deadline_missed(JobMeasurement *job)
{
  job->record.deadline_missed = true;
  ++deadline_misses;
}

bool metrics_check_deadline(JobMeasurement *job, uint32_t now, uint32_t *alarm_us)
{
  if (!job->active || !job->has_deadline || job->record.deadline_missed)
  {
    return false;
  }
  *alarm_us = job->record.deadline_us + 1U;
  if (!time_reached_us(now, *alarm_us))
  {
    return true;
  }

  mark_deadline_missed(job);
  JobMetrics snapshot = job->record;
  snapshot.event = JOB_DEADLINE_PASSED;
  if (job->segment_open)
  {
    snapshot.scheduled_cycles += cycle_counter_elapsed(job->segment_start_cycles, cycle_counter_now());
  }
  enqueue(&snapshot);
  return false;
}

uint32_t metrics_deadline_misses(void)
{
  return deadline_misses;
}

void metrics_complete(JobMeasurement *job, uint32_t end_us, uint32_t end_cycles)
{
  metrics_switch_out(job, end_cycles);
  job->record.completion_us = end_us;
  if (job->has_deadline && !job->record.deadline_missed &&
      time_reached_us(end_us, job->record.deadline_us + 1U))
  {
    mark_deadline_missed(job);
  }
  job->active = false;
  enqueue(&job->record);
}

bool metrics_pop(JobMetrics *record)
{
  taskENTER_CRITICAL();
  const bool available = consumed != written;
  if (available)
  {
    *record = completed[consumed % METRICS_BUFFER_CAPACITY];
    ++consumed;
  }
  taskEXIT_CRITICAL();
  return available;
}

MetricsBufferStats metrics_buffer_stats(void)
{
  taskENTER_CRITICAL();
  const MetricsBufferStats stats = {
    .dropped = dropped, .peak_queued = peak_queued, .queued = written - consumed
  };
  taskEXIT_CRITICAL();
  return stats;
}
