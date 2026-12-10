#include "tim2_alarm.h"

#include "experiment_config.h"
#include "main.h"
#include "timebase.h"
#include "FreeRTOS.h"

_Static_assert(RELEASE_IRQ_PRIORITY >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY &&
               RELEASE_IRQ_PRIORITY <= configLIBRARY_LOWEST_INTERRUPT_PRIORITY,
               "TIM2 compare must run at a priority that can use FreeRTOS FromISR APIs");

void tim2_alarm_arm(uint32_t deadline_us)
{
  TIM2->CCR1 = deadline_us;
  /* If CNT already passed the compare, do not wait for a whole counter wrap. */
  if (time_reached_us(time_now_us(), deadline_us))
  {
    NVIC_SetPendingIRQ(TIM2_IRQn);
  }
}

void tim2_alarm_acknowledge(void)
{
  TIM2->SR = ~TIM_SR_CC1IF;
}

void tim2_alarm_start(uint32_t deadline_us)
{
  TIM2->CCER &= ~TIM_CCER_CC1E;
  TIM2->CCMR1 &= ~(TIM_CCMR1_CC1S | TIM_CCMR1_OC1M | TIM_CCMR1_OC1PE);
  tim2_alarm_acknowledge();
  NVIC_ClearPendingIRQ(TIM2_IRQn);
  NVIC_SetPriority(TIM2_IRQn, RELEASE_IRQ_PRIORITY);
  tim2_alarm_arm(deadline_us);
  TIM2->DIER |= TIM_DIER_CC1IE;
  NVIC_EnableIRQ(TIM2_IRQn);
}

void tim2_alarm_stop(void)
{
  TIM2->DIER &= ~TIM_DIER_CC1IE;
  NVIC_DisableIRQ(TIM2_IRQn);
  tim2_alarm_acknowledge();
  NVIC_ClearPendingIRQ(TIM2_IRQn);
}

void tim2_alarm_pend(void)
{
  NVIC_SetPendingIRQ(TIM2_IRQn);
}
