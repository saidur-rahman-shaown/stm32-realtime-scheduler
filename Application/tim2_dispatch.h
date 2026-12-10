#ifndef TIM2_DISPATCH_H
#define TIM2_DISPATCH_H

#include "FreeRTOS.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
  uint32_t first_us;
  /* Service bounded work and return the next alarm, or false when inactive. */
  bool (*service)(uint32_t now, BaseType_t *woken, uint32_t *next_us);
} Tim2EventSource;

/* Start sources in service order. Put a cutoff before its producers. */
bool tim2_dispatch_start(const Tim2EventSource sources[], size_t count);
/* Disable CC1 without stopping the free-running counter. Call from task context. */
void tim2_dispatch_stop(void);
/* Request reevaluation after already-admitted work drains. */
void tim2_dispatch_request_service(void);
/* Sporadic adapter, at a switch hook or with kernel-safe interrupts masked. */
void tim2_dispatch_request_service_serialized(void);
bool tim2_dispatch_running(void);

#endif
