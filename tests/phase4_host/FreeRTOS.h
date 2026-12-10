#ifndef TEST_FREERTOS_H
#define TEST_FREERTOS_H

#include <stdint.h>
#include <assert.h>

typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t StackType_t;
typedef struct { unsigned priority; } StaticTask_t;
typedef StaticTask_t *TaskHandle_t;

#define pdFALSE 0
#define pdTRUE 1
#define configMAX_PRIORITIES 56U
#define portMAX_DELAY UINT32_MAX
#define configASSERT(condition) assert(condition)
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define portYIELD_FROM_ISR(woken) test_yield_from_isr(woken)

void test_yield_from_isr(BaseType_t woken);

#endif
