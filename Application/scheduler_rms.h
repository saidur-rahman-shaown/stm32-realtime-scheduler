#ifndef SCHEDULER_RMS_H
#define SCHEDULER_RMS_H

#include "tasks.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum
{
  RMS_RESPONSE_WITHIN_DEADLINE,
  RMS_RESPONSE_EXCEEDS_DEADLINE,
  RMS_RESPONSE_INCONCLUSIVE
} RmsResponseStatus;

/* Sort valid periodic definitions in place, shortest period first. Ties use
 * ascending TaskId. The last entry gets lowest_priority. */
bool rms_assign_priorities(const TaskConfig *tasks[], size_t count,
                           unsigned lowest_priority, unsigned priorities[]);

/* Utilization is a fraction. Call with valid periodic definitions. */
double rms_utilization(const TaskConfig *const tasks[], size_t count);
double rms_utilization_bound(size_t count);

/* Analyze the task at index in the validated, priority-ordered array. A response
 * value is provided only for WITHIN_DEADLINE. The model assumes constrained deadlines. */
RmsResponseStatus rms_response_time_us(const TaskConfig *const tasks[], size_t index,
                                      uint32_t *response_us);

#endif
