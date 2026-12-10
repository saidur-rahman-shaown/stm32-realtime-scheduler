#ifndef TIM2_ALARM_H
#define TIM2_ALARM_H

#include <stdint.h>

/* Internal CC1 compare on the existing free-running TIM2 timebase. */
void tim2_alarm_start(uint32_t deadline_us);
void tim2_alarm_arm(uint32_t deadline_us);
void tim2_alarm_acknowledge(void);
void tim2_alarm_stop(void);
void tim2_alarm_pend(void);

#endif
