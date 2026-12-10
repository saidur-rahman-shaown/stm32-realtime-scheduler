#include "tasks.h"

#include "workload.h"
#include "mixed_config.h"

#include <stddef.h>

/* ID, name, type, budget, period, deadline, release offset, and trace channel. */
static const TaskConfig task_configs[TASK_COUNT] =
{
  [TASK_1]         = {TASK_1,         "Task1",     TASK_PERIODIC,      MIXED_TASK1, TRACE_TASK1},
  [TASK_2]         = {TASK_2,         "Task2",     TASK_PERIODIC,      MIXED_TASK2, TRACE_TASK2},
  [TASK_3]         = {TASK_3,         "Task3",     TASK_PERIODIC,      MIXED_TASK3, TRACE_TASK3},
  [TASK_APERIODIC] = {TASK_APERIODIC, "Aperiodic", TASK_EVENT_DRIVEN,  MIXED_APERIODIC_US, 0U, 0U, 0U, TRACE_APERIODIC}
};

const TaskConfig *tasks_get_config(TaskId id)
{
  if ((unsigned)id >= TASK_COUNT)
  {
    return NULL;
  }
  return &task_configs[id];
}

void tasks_execute(uint32_t calibrated_iterations)
{
  workload_run(calibrated_iterations);
}
