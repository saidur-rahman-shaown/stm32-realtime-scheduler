#include "trace.h"

#include "main.h"

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t mask;
} TracePin;

static const TracePin trace_pins[TRACE_CHANNEL_COUNT] =
{
  [TRACE_TASK1]     = {TRACE_TASK1_GPIO_Port, TRACE_TASK1_Pin},
  [TRACE_ARRIVAL]   = {TRACE_ARRIVAL_GPIO_Port, TRACE_ARRIVAL_Pin},
  [TRACE_TASK2]     = {TRACE_TASK2_GPIO_Port, TRACE_TASK2_Pin},
  [TRACE_SERVER]    = {TRACE_SERVER_GPIO_Port, TRACE_SERVER_Pin},
  [TRACE_TASK3]     = {TRACE_TASK3_GPIO_Port, TRACE_TASK3_Pin},
  [TRACE_SCHEDULER] = {TRACE_SCHEDULER_GPIO_Port, TRACE_SCHEDULER_Pin},
  [TRACE_APERIODIC] = {TRACE_APERIODIC_GPIO_Port, TRACE_APERIODIC_Pin},
  [TRACE_DEADLINE]  = {TRACE_DEADLINE_GPIO_Port, TRACE_DEADLINE_Pin}
};

void trace_set(TraceChannel channel)
{
  const TracePin *pin = &trace_pins[channel];
  pin->port->BSRR = pin->mask;
}

void trace_reset(TraceChannel channel)
{
  const TracePin *pin = &trace_pins[channel];
  pin->port->BSRR = (uint32_t)pin->mask << 16;
}
