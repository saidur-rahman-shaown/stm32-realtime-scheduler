#ifndef EXPERIMENT_H
#define EXPERIMENT_H

/* After hardware initialization and before FreeRTOS starts, prepare the
 * selected experiment, including any workload calibration. */
void experiment_init(void);

/* Run the selected experiment's application task after FreeRTOS starts. */
void experiment_run(void);

#endif
