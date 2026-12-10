#ifndef APERIODIC_ARRIVAL_H
#define APERIODIC_ARRIVAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { ARRIVAL_DETERMINISTIC, ARRIVAL_POISSON, ARRIVAL_BURST } AperiodicArrivalModel;

typedef struct
{
  AperiodicArrivalModel model;
  uint32_t interval_us;
  uint32_t seed;
  uint32_t burst_jobs;
  uint32_t burst_spacing_us;
  uint32_t burst_period_us;
} AperiodicArrivalConfig;

typedef struct
{
  AperiodicArrivalConfig config;
  uint32_t rng;
  uint32_t offset_us;
  uint32_t in_burst;
  bool started;
  bool exhausted;
} AperiodicArrivalGenerator;

bool aperiodic_arrival_init(AperiodicArrivalGenerator *generator, const AperiodicArrivalConfig *config);
/* First offset is zero. Returns false if the next offset cannot fit the TIM2 half range. */
bool aperiodic_arrival_next(AperiodicArrivalGenerator *generator, uint32_t *offset_us);

enum { ARRIVAL_NOT_OFFERED, ARRIVAL_ADMITTED, ARRIVAL_REJECTED };

typedef struct
{
  uint32_t offset_us;
  uint32_t actual_us;
  uint8_t occupancy;
  uint8_t status;
} AperiodicArrivalSample;

typedef struct
{
  uint32_t *timestamps;
  uint8_t *outcomes;
  size_t count;
  size_t offered;
  uint32_t epoch_us;
  uint32_t window_us;
  uint32_t deferred_batches;
  uint32_t retry_us;
  bool deferred;
} AperiodicArrivalTrace;

/* Generate the entire finite plan before enabling the timer. */
bool aperiodic_trace_prepare(AperiodicArrivalTrace *trace, uint32_t timestamps[], uint8_t outcomes[],
                             size_t count, const AperiodicArrivalConfig *config, uint32_t lead_us);

/* Store every scheduled offset in [0, window_us). Reject insufficient capacity. */
bool aperiodic_trace_prepare_window(AperiodicArrivalTrace *trace, uint32_t timestamps[], uint8_t outcomes[],
                                    size_t capacity, const AperiodicArrivalConfig *config, uint32_t window_us);

/* Read offered entries in order with a fresh generator using the original configuration. */
bool aperiodic_trace_read(const AperiodicArrivalTrace *trace, AperiodicArrivalGenerator *generator,
                          size_t index, AperiodicArrivalSample *sample);

typedef void (*AperiodicArrivalOffer)(uint32_t id, uint32_t scheduled_us, AperiodicArrivalSample *sample);

/* Set epoch_us before the first call. Service due events in ISR context. The
 * callback records the admission outcome. Returns false after trace exhaustion. */
bool aperiodic_trace_service(AperiodicArrivalTrace *trace, uint32_t now,
                             AperiodicArrivalOffer offer, uint32_t *next_us);

#endif
