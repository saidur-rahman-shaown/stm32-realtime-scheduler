#ifndef PERIODIC_TELEMETRY_H
#define PERIODIC_TELEMETRY_H

#include <stdbool.h>

/* Initialize the USART2 TX DMA and write the stream marker before releases. */
bool periodic_telemetry_init(void);
/* Service one reporter iteration. Return true if no transfer or jobs remain. */
bool periodic_telemetry_poll(bool include_status);

/* Run from a task below all periodic workers. Every transfer is asynchronous. */
void periodic_telemetry_run(void);

#endif
