#ifndef TIMEBASE_H
#define TIMEBASE_H

#include <stdbool.h>
#include <stdint.h>

/* Read the running 1 MHz TIM2 counter. */
uint32_t time_now_us(void);

/* Measure elapsed time since start_us for intervals shorter than one rollover. */
uint32_t time_elapsed_us(uint32_t start_us);

/* Order counter values separated by less than half a TIM2 rollover. */
static inline bool time_reached_us(uint32_t now, uint32_t deadline)
{
  return now - deadline <= INT32_MAX;
}

/* Poll TIM2 until duration_us has elapsed. */
void delay_us(uint32_t duration_us);

#endif
