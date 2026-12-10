#include "tim2_dispatch.h"

#include "task.h"
#include "timebase.h"
#include "tim2_alarm.h"

#ifdef REALTIME_SPORADIC_EXPERIMENT
#include "sporadic_runtime.h"
enum { TIM2_MAX_EVENT_SOURCES = 4 };
#else
enum { TIM2_MAX_EVENT_SOURCES = 3 };
#endif
static Tim2EventSource active_sources[TIM2_MAX_EVENT_SOURCES];
static size_t source_count;

static uint32_t until_alarm(uint32_t now, uint32_t alarm)
{
  return time_reached_us(now, alarm) ? 0U : alarm - now;
}

void TIM2_IRQHandler(void)
{
#ifdef REALTIME_SPORADIC_EXPERIMENT
  const uint32_t entry_cycles = sporadic_runtime_irq_begin();
#endif
  tim2_alarm_acknowledge();
  const uint32_t now = time_now_us();
  uint32_t wait_us = UINT32_MAX;
  BaseType_t woken = pdFALSE;
  for (size_t i = 0; i < source_count; ++i)
  {
    uint32_t next;
    if (active_sources[i].service(now, &woken, &next))
    {
      const uint32_t wait = until_alarm(now, next);
      if (wait < wait_us)
      {
        wait_us = wait;
      }
    }
  }
  if (wait_us != UINT32_MAX)
  {
    tim2_alarm_arm(now + wait_us);
  }
  else
  {
    tim2_alarm_stop();
    source_count = 0U;
  }
  portYIELD_FROM_ISR(woken);
#ifdef REALTIME_SPORADIC_EXPERIMENT
  sporadic_runtime_irq_end(entry_cycles);
#endif
}

bool tim2_dispatch_start(const Tim2EventSource sources[], size_t count)
{
  if (source_count != 0U || count == 0U || count > TIM2_MAX_EVENT_SOURCES)
  {
    return false;
  }
  const uint32_t now = time_now_us();
  uint32_t wait_us = UINT32_MAX;
  for (size_t i = 0; i < count; ++i)
  {
    if (sources[i].service == NULL)
    {
      return false;
    }
    const uint32_t wait = until_alarm(now, sources[i].first_us);
    if (wait < wait_us)
    {
      wait_us = wait;
    }
    active_sources[i] = sources[i];
  }
  source_count = count;
  tim2_alarm_start(now + wait_us);
  return true;
}

void tim2_dispatch_stop(void)
{
  taskENTER_CRITICAL();
  tim2_alarm_stop();
  source_count = 0U;
  taskEXIT_CRITICAL();
}

void tim2_dispatch_request_service_serialized(void)
{
  if (source_count != 0U)
  {
    tim2_alarm_pend();
  }
}

void tim2_dispatch_request_service(void)
{
  taskENTER_CRITICAL();
  tim2_dispatch_request_service_serialized();
  taskEXIT_CRITICAL();
}

bool tim2_dispatch_running(void)
{
  taskENTER_CRITICAL();
  const bool running = source_count != 0U;
  taskEXIT_CRITICAL();
  return running;
}
