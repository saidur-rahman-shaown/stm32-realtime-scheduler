#ifndef CYCLE_COUNTER_H
#define CYCLE_COUNTER_H

#include <stdbool.h>
#include <stdint.h>

/* Enable CYCCNT and check that it advances. */
bool cycle_counter_init(void);
uint32_t cycle_counter_now(void);

/* Valid for intervals shorter than one full 32-bit counter cycle. */
uint32_t cycle_counter_elapsed(uint32_t start, uint32_t end);
double cycle_counter_to_us(uint32_t cycles);

#endif
