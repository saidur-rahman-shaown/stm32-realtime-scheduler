#ifndef TEST_TASK_H
#define TEST_TASK_H

#include "FreeRTOS.h"

#define taskSCHEDULER_RUNNING 2

TaskHandle_t xTaskCreateStatic(void (*entry)(void *), const char *name, uint32_t depth,
                               void *argument, UBaseType_t priority, StackType_t *stack,
                               StaticTask_t *tcb);
int xTaskGetSchedulerState(void);
uint32_t ulTaskNotifyTake(BaseType_t clear, uint32_t timeout);
void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken);

#endif
