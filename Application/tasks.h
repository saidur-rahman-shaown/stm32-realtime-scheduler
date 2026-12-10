#ifndef TASKS_H
#define TASKS_H

#include "trace.h"

#include <stdint.h>

typedef enum
{
  TASK_1,
  TASK_2,
  TASK_3,
  TASK_APERIODIC,
  TASK_COUNT
} TaskId;

typedef enum
{
  TASK_PERIODIC,
  TASK_EVENT_DRIVEN
} TaskType;

/* Period and deadline are zero when not specified for an event-driven job. */
typedef struct
{
  TaskId id;
  const char *name;
  TaskType type;
  uint32_t execution_budget_us;
  uint32_t period_us;
  uint32_t relative_deadline_us;
  uint32_t initial_release_offset_us;
  TraceChannel trace_channel;
} TaskConfig;

/* Return the immutable task definition, or NULL for an invalid ID. */
const TaskConfig *tasks_get_config(TaskId id);

/* Run one preemptible job with the iteration count measured for its budget. */
void tasks_execute(uint32_t calibrated_iterations);

#endif
