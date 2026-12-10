#include "cycle_counter.h"

#include "stm32f4xx.h"

bool cycle_counter_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  if ((DWT->CTRL & DWT_CTRL_NOCYCCNT_Msk) != 0U)
  {
    return false;
  }

  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  __DSB();
  __ISB();

  const uint32_t start = DWT->CYCCNT;
  __NOP();
  __NOP();
  __NOP();
  return DWT->CYCCNT != start;
}

uint32_t cycle_counter_now(void)
{
  return DWT->CYCCNT;
}

uint32_t cycle_counter_elapsed(uint32_t start, uint32_t end)
{
  return end - start;
}

double cycle_counter_to_us(uint32_t cycles)
{
  return (double)cycles * 1000000.0 / (double)SystemCoreClock;
}
