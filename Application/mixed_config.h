#ifndef MIXED_CONFIG_H
#define MIXED_CONFIG_H

/* The Phase 8 runner emits this header into the isolated build directory. */
#ifdef REALTIME_PHASE8
#include "phase8_generated.h"
#else
#define MIXED_TASK1 1000U, 10000U, 10000U, 0U
#define MIXED_TASK2 3000U, 20000U, 20000U, 0U
#define MIXED_TASK3 5000U, 50000U, 50000U, 0U
#define MIXED_APERIODIC_US 2000U
#define MIXED_INTERVAL_US 10000U
#define MIXED_SEED 0x13579BDFU
#define MIXED_BURST_JOBS 4U
#define MIXED_BURST_SPACING_US 500U
#define MIXED_BURST_PERIOD_US 40000U
#define MIXED_SERVER_PERIOD_US 10000U
#define MIXED_DRAIN_US 1000000U
#endif

#endif
