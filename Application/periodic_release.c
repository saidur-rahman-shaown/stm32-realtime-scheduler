#include "periodic_release.h"

#include "experiment_config.h"
#include "scheduler.h"
#include "timebase.h"

enum { DEADLINE_PULSE_US = 12 };

typedef struct
{
  const TaskConfig *task;
  uint32_t next_release_us;
  uint32_t job_id;
} PeriodicSlot;

static PeriodicSlot slots[SCHEDULER_MAX_WORKERS];
static size_t slot_count;
static bool releasing;
static bool has_cutoff;
static uint32_t cutoff_us;
static PeriodicReleaseStats stats;
static uint32_t indicated_misses;
static bool deadline_high;
static uint32_t deadline_pulse_end_us;

static void offer_release(PeriodicSlot *slot, uint32_t now, BaseType_t *higher_priority_woken)
{
  /* Offer the newest due release. Earlier ones are stale, even if the worker
   * is idle. One division bounds recovery after an arbitrarily large backlog. */
  const uint32_t period = slot->task->period_us;
  const uint32_t skipped = (now - slot->next_release_us) / period;
  const uint32_t scheduled = slot->next_release_us + skipped * period;
  const uint32_t actual = time_now_us();
  if (has_cutoff && time_reached_us(actual, cutoff_us))
  {
    return;
  }
  stats.stale_drops += skipped;
  slot->job_id += skipped + 1U;
  slot->next_release_us = scheduled + period;

  const JobRelease release = {
    .job_id = slot->job_id,
    .scheduled_us = scheduled,
    .actual_us = actual,
    .relative_deadline_us = slot->task->relative_deadline_us
  };
  switch (scheduler_release_from_isr(slot->task->id, &release, higher_priority_woken))
  {
    case SCHEDULER_RELEASE_ACCEPTED:
      break;
    case SCHEDULER_RELEASE_ACTIVE:
      ++stats.active_overruns;
      break;
    case SCHEDULER_RELEASE_UNAVAILABLE:
      ++stats.unavailable_drops;
      break;
  }
}

static void consider_alarm(uint32_t candidate, uint32_t now, uint32_t *wait_us)
{
  if (candidate - now < *wait_us)
  {
    *wait_us = candidate - now;
  }
}

static bool service_periodic(uint32_t now, BaseType_t *higher_priority_woken, uint32_t *next_us)
{
  bool release_batch = false;
  uint32_t wait_us = UINT32_MAX;

  for (size_t i = 0; i < slot_count; ++i)
  {
    PeriodicSlot *slot = &slots[i];
    if (releasing)
    {
      if (time_reached_us(now, slot->next_release_us))
      {
        if (!release_batch)
        {
          trace_set(TRACE_ARRIVAL);
          release_batch = true;
        }
        offer_release(slot, now, higher_priority_woken);
      }
      consider_alarm(slot->next_release_us, now, &wait_us);
    }

    uint32_t deadline_alarm;
    if (scheduler_check_deadline_from_isr(slot->task->id, now, &deadline_alarm))
    {
      consider_alarm(deadline_alarm, now, &wait_us);
    }
  }
  if (release_batch)
  {
    trace_reset(TRACE_ARRIVAL);
  }

  const uint32_t misses = metrics_deadline_misses();
  if (misses != indicated_misses)
  {
    indicated_misses = misses;
    trace_set(TRACE_DEADLINE);
    deadline_high = true;
    deadline_pulse_end_us = time_now_us() + DEADLINE_PULSE_US;
  }
  else if (deadline_high && time_reached_us(now, deadline_pulse_end_us))
  {
    trace_reset(TRACE_DEADLINE);
    deadline_high = false;
  }
  if (deadline_high)
  {
    consider_alarm(deadline_pulse_end_us, now, &wait_us);
  }
  *next_us = now + wait_us;
  return wait_us != UINT32_MAX;
}

static bool prepare_at(const TaskConfig *const tasks[], size_t count, uint32_t now,
                       uint32_t epoch_us, Tim2EventSource *source)
{
  const uint32_t lead_us = epoch_us - now;
  if (slot_count != 0U || count == 0U || count > SCHEDULER_MAX_WORKERS || lead_us > INT32_MAX)
  {
    return false;
  }
  for (size_t i = 0; i < count; ++i)
  {
    const TaskConfig *task = tasks[i];
    if (task == NULL || task->type != TASK_PERIODIC || task->period_us == 0U ||
        task->period_us > INT32_MAX || task->relative_deadline_us == 0U ||
        task->relative_deadline_us >= INT32_MAX ||
        task->initial_release_offset_us > INT32_MAX - lead_us ||
        scheduler_get_runtime(task->id) == NULL)
    {
      return false;
    }
    for (size_t j = 0; j < i; ++j)
    {
      if (tasks[j]->id == task->id)
      {
        return false;
      }
    }
  }

  uint32_t wait_us = UINT32_MAX;
  for (size_t i = 0; i < count; ++i)
  {
    slots[i].task = tasks[i];
    slots[i].next_release_us = epoch_us + tasks[i]->initial_release_offset_us;
    consider_alarm(slots[i].next_release_us, now, &wait_us);
  }
  slot_count = count;
  releasing = true;
  *source = (Tim2EventSource){ .first_us = now + wait_us, .service = service_periodic };
  return true;
}

bool periodic_release_prepare(const TaskConfig *const tasks[], size_t count, uint32_t epoch_us,
                              Tim2EventSource *source)
{
  return prepare_at(tasks, count, time_now_us(), epoch_us, source);
}

bool periodic_release_start(const TaskConfig *const tasks[], size_t count, uint32_t lead_us)
{
  const uint32_t now = time_now_us();
  Tim2EventSource source;
  return prepare_at(tasks, count, now, now + lead_us, &source) &&
         tim2_dispatch_start(&source, 1U);
}

void periodic_release_close(void)
{
  taskENTER_CRITICAL();
  releasing = false;
  taskEXIT_CRITICAL();
}

void periodic_release_set_cutoff(uint32_t deadline_us)
{
  cutoff_us = deadline_us;
  has_cutoff = true;
}

uint32_t periodic_release_close_at_from_isr(uint32_t deadline_us)
{
  releasing = false;
  uint32_t missed = 0U;
  for (size_t i = 0; i < slot_count; ++i)
  {
    const PeriodicSlot *slot = &slots[i];
    if (!time_reached_us(slot->next_release_us, deadline_us))
    {
      missed += 1U + (deadline_us - slot->next_release_us - 1U) / slot->task->period_us;
    }
  }
  return missed;
}

PeriodicReleaseStats periodic_release_stats(void)
{
  taskENTER_CRITICAL();
  PeriodicReleaseStats snapshot = stats;
  snapshot.deadline_misses = metrics_deadline_misses();
  taskEXIT_CRITICAL();
  return snapshot;
}
