#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "metrics.h"
#include "FreeRTOS.h"
#include "task.h"

/* Mutable state for one registered worker. The task definition stays const. */
typedef struct TaskRuntime
{
  const TaskConfig *config;
  TaskHandle_t handle;
  uint32_t calibrated_iterations;
  bool selected;
  JobMeasurement job;
} TaskRuntime;

/* Before FreeRTOS starts, initialize DWT and the shared workload calibrator. */
bool scheduler_init(void);

/* Before FreeRTOS starts, calibrate this task and create its static worker at
 * the priority chosen by the experiment or policy. */
bool scheduler_register_task(TaskId id, UBaseType_t priority);

/* From a task after FreeRTOS starts, enable releases for registered workers. */
bool scheduler_start(void);

/* Look up runtime state, or NULL if the task is unregistered. Use a critical
 * section when reading a consistent snapshot of fields updated asynchronously. */
const TaskRuntime *scheduler_get_runtime(TaskId id);

/* Internal hook lookup by native task handle. Returns NULL for idle and other
 * unregistered tasks. Called while FreeRTOS serializes task switching. */
TaskRuntime *scheduler_find_worker(const void *handle);

typedef enum
{
  SCHEDULER_RELEASE_ACCEPTED,
  SCHEDULER_RELEASE_ACTIVE,
  SCHEDULER_RELEASE_UNAVAILABLE
} SchedulerReleaseResult;

/* Record and notify one release at an RTOS-safe interrupt priority. The
 * caller can accumulate wakeups across releases and yield once after all. */
SchedulerReleaseResult scheduler_release_from_isr(TaskId id, const JobRelease *release,
                                                  BaseType_t *higher_priority_woken);

/* Snapshot an overdue active job or return the time of its next deadline check. */
bool scheduler_check_deadline_from_isr(TaskId id, uint32_t now, uint32_t *alarm_us);

/* From a task, check whether any worker has an unfinished job. */
bool scheduler_has_active_jobs(void);

#endif
