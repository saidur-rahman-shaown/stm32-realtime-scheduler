#ifndef TEST_SPORADIC_FREERTOS_H
#define TEST_SPORADIC_FREERTOS_H

#include "../phase4_host/FreeRTOS.h"

#undef taskENTER_CRITICAL
#undef taskEXIT_CRITICAL
#define taskENTER_CRITICAL() test_enter_critical()
#define taskEXIT_CRITICAL() test_exit_critical()
void test_enter_critical(void);
void test_exit_critical(void);
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t handle);

#endif
