#ifndef WORKLOAD_CALIBRATION_H
#define WORKLOAD_CALIBRATION_H

#include <stdbool.h>
#include <stdint.h>

/* Before starting FreeRTOS, initialize DWT and measure the calibration harness. */
bool workload_calibration_init(void);

/* Before starting FreeRTOS, measure and report budget_us. Return iterations only
 * when the measured mean is within 0.5% of the requested budget. */
bool workload_calibrate(uint32_t budget_us, uint32_t *iterations);
bool workload_calibrate_chunked(uint32_t budget_us, uint32_t *iterations);

#endif
