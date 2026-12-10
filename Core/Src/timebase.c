#include "timebase.h"

#include "stm32f4xx.h"

uint32_t time_now_us(void)
{
  return TIM2->CNT;
}

uint32_t time_elapsed_us(uint32_t start_us)
{
  return time_now_us() - start_us;
}

void delay_us(uint32_t duration_us)
{
  const uint32_t start_us = time_now_us();

  while (time_elapsed_us(start_us) < duration_us)
  {
    /* Wait for the hardware counter. */
  }
}
