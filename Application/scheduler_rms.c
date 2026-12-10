#include "scheduler_rms.h"

#include <limits.h>
#include <math.h>

static bool outranks(const TaskConfig *left, const TaskConfig *right)
{
  return left->period_us < right->period_us ||
         (left->period_us == right->period_us && left->id < right->id);
}

bool rms_assign_priorities(const TaskConfig *tasks[], size_t count,
                           unsigned lowest_priority, unsigned priorities[])
{
  if (count == 0U || count - 1U > UINT_MAX - lowest_priority)
  {
    return false;
  }

  for (size_t i = 0; i < count; ++i)
  {
    const TaskConfig *task = tasks[i];
    if (task == NULL || task->type != TASK_PERIODIC || task->execution_budget_us == 0U ||
        task->period_us == 0U || task->relative_deadline_us == 0U)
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

  for (size_t i = 0; i < count; ++i)
  {
    const TaskConfig *task = tasks[i];
    size_t position = i;
    while (position > 0U && outranks(task, tasks[position - 1U]))
    {
      tasks[position] = tasks[position - 1U];
      --position;
    }
    tasks[position] = task;
    priorities[i] = lowest_priority + (unsigned)(count - 1U - i);
  }
  return true;
}

double rms_utilization(const TaskConfig *const tasks[], size_t count)
{
  double utilization = 0.0;
  for (size_t i = 0; i < count; ++i)
  {
    utilization += (double)tasks[i]->execution_budget_us / tasks[i]->period_us;
  }
  return utilization;
}

double rms_utilization_bound(size_t count)
{
  return count == 0U ? 0.0 : (double)count * (pow(2.0, 1.0 / (double)count) - 1.0);
}

RmsResponseStatus rms_response_time_us(const TaskConfig *const tasks[], size_t index,
                                      uint32_t *response_us)
{
  const TaskConfig *task = tasks[index];
  const uint32_t deadline = task->relative_deadline_us;
  uint32_t response = task->execution_budget_us;
  if (deadline > task->period_us)
  {
    return RMS_RESPONSE_INCONCLUSIVE;
  }
  if (response > deadline)
  {
    return RMS_RESPONSE_EXCEEDS_DEADLINE;
  }

  /* Bound startup work for very large or pathological inputs. */
  for (unsigned step = 0; step < 4096U; ++step)
  {
    uint32_t next = task->execution_budget_us;
    for (size_t j = 0; j < index; ++j)
    {
      const TaskConfig *higher = tasks[j];
      const uint32_t period = higher->period_us;
      const uint32_t releases = response / period + (response % period != 0U);
      const uint64_t interference = (uint64_t)releases * higher->execution_budget_us;
      if (interference > deadline - next)
      {
        return RMS_RESPONSE_EXCEEDS_DEADLINE;
      }
      next += (uint32_t)interference;
    }
    if (next == response)
    {
      *response_us = response;
      return RMS_RESPONSE_WITHIN_DEADLINE;
    }
    response = next;
  }
  return RMS_RESPONSE_INCONCLUSIVE;
}
