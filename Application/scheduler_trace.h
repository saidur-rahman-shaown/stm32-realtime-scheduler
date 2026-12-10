#ifndef SCHEDULER_TRACE_H
#define SCHEDULER_TRACE_H

struct TaskRuntime;

/* Register a queue-driven worker before the scheduler starts. */
void scheduler_trace_register_worker(struct TaskRuntime *worker);
/* Queue-driven task starts/finishes a job while already selected. Call with
 * scheduler access serialized, as for metrics_release/metrics_complete. */
void scheduler_trace_begin_job(struct TaskRuntime *worker);
void scheduler_trace_finish_job(struct TaskRuntime *worker);

/* FreeRTOS hook called with the outgoing task handle (pxCurrentTCB). */
void scheduler_trace_switched_out(const void *task);

/* FreeRTOS hook called with the incoming task handle (pxCurrentTCB). */
void scheduler_trace_switched_in(const void *task);

#endif
