#ifndef TRACE_H
#define TRACE_H

/* Signals are ordered by logic analyzer channel, CH1 through CH8. */
typedef enum
{
  TRACE_TASK1,
  TRACE_ARRIVAL,
  TRACE_TASK2,
  TRACE_SERVER,
  TRACE_TASK3,
  TRACE_SCHEDULER,
  TRACE_APERIODIC,
  TRACE_DEADLINE,
  TRACE_CHANNEL_COUNT
} TraceChannel;

void trace_set(TraceChannel channel);
void trace_reset(TraceChannel channel);

#endif
