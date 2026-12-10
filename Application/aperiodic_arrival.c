#include "aperiodic_arrival.h"

#include "experiment_config.h"
#include "timebase.h"

#include <math.h>

enum { OUTCOME_REJECTED = 0x80, OUTCOME_OCCUPANCY = 0x7f };
_Static_assert((unsigned)APERIODIC_PENDING_CAPACITY <= OUTCOME_OCCUPANCY, "Trace occupancy must fit seven bits");

bool aperiodic_arrival_init(AperiodicArrivalGenerator *generator, const AperiodicArrivalConfig *config)
{
  switch (config->model)
  {
    case ARRIVAL_DETERMINISTIC:
      if (config->interval_us == 0U || config->interval_us > INT32_MAX)
      {
        return false;
      }
      break;
    case ARRIVAL_POISSON:
      /* The smallest uniform draw has -log(u) < 23. */
      if (config->interval_us == 0U || config->interval_us > INT32_MAX / 23U || config->seed == 0U)
      {
        return false;
      }
      break;
    case ARRIVAL_BURST:
      if (config->burst_jobs == 0U || config->burst_period_us > INT32_MAX ||
          (uint64_t)(config->burst_jobs - 1U) * config->burst_spacing_us >= config->burst_period_us)
      {
        return false;
      }
      break;
    default:
      return false;
  }
  *generator = (AperiodicArrivalGenerator){ .config = *config, .rng = config->seed };
  return true;
}

static uint32_t poisson_interval(AperiodicArrivalGenerator *generator)
{
  uint32_t draw = generator->rng;
  draw ^= draw << 13;
  draw ^= draw >> 17;
  draw ^= draw << 5;
  generator->rng = draw;
  const double uniform = ((double)draw + 0.5) / 4294967296.0;
  const uint32_t interval = (uint32_t)(-log(uniform) * generator->config.interval_us + 0.5);
  return interval == 0U ? 1U : interval;
}

bool aperiodic_arrival_next(AperiodicArrivalGenerator *generator, uint32_t *offset_us)
{
  if (generator->exhausted)
  {
    return false;
  }
  const AperiodicArrivalConfig *config = &generator->config;
  uint32_t interval = 0U;
  if (generator->started)
  {
    switch (config->model)
    {
      case ARRIVAL_DETERMINISTIC:
        interval = config->interval_us;
        break;
      case ARRIVAL_POISSON:
        interval = poisson_interval(generator);
        break;
      case ARRIVAL_BURST:
        ++generator->in_burst;
        if (generator->in_burst < config->burst_jobs)
        {
          interval = config->burst_spacing_us;
        }
        else
        {
          generator->in_burst = 0U;
          interval = config->burst_period_us - (config->burst_jobs - 1U) * config->burst_spacing_us;
        }
        break;
    }
  }
  if (interval > INT32_MAX - generator->offset_us)
  {
    generator->exhausted = true;
    return false;
  }
  generator->started = true;
  generator->offset_us += interval;
  *offset_us = generator->offset_us;
  return true;
}

bool aperiodic_trace_prepare(AperiodicArrivalTrace *trace, uint32_t timestamps[], uint8_t outcomes[],
                             size_t count, const AperiodicArrivalConfig *config, uint32_t lead_us)
{
  AperiodicArrivalGenerator generator;
  if (count == 0U || count > UINT32_MAX || lead_us > INT32_MAX || !aperiodic_arrival_init(&generator, config))
  {
    return false;
  }
  for (size_t i = 0; i < count; ++i)
  {
    uint32_t offset;
    if (!aperiodic_arrival_next(&generator, &offset) || offset > INT32_MAX - lead_us)
    {
      return false;
    }
    timestamps[i] = offset;
  }
  *trace = (AperiodicArrivalTrace){ .timestamps = timestamps, .outcomes = outcomes, .count = count };
  return true;
}

bool aperiodic_trace_read(const AperiodicArrivalTrace *trace, AperiodicArrivalGenerator *generator,
                          size_t index, AperiodicArrivalSample *sample)
{
  if (index >= trace->offered || !aperiodic_arrival_next(generator, &sample->offset_us))
  {
    return false;
  }
  const uint8_t outcome = trace->outcomes[index];
  sample->actual_us = trace->timestamps[index];
  sample->occupancy = outcome & OUTCOME_OCCUPANCY;
  sample->status = (outcome & OUTCOME_REJECTED) != 0U ? ARRIVAL_REJECTED : ARRIVAL_ADMITTED;
  return true;
}

bool aperiodic_trace_prepare_window(AperiodicArrivalTrace *trace, uint32_t timestamps[], uint8_t outcomes[],
                                    size_t capacity, const AperiodicArrivalConfig *config, uint32_t window_us)
{
  AperiodicArrivalGenerator generator;
  if (window_us == 0U || window_us > INT32_MAX || !aperiodic_arrival_init(&generator, config))
  {
    return false;
  }
  size_t count = 0U;
  uint32_t offset;
  while (aperiodic_arrival_next(&generator, &offset) && offset < window_us)
  {
    if (count == capacity || count == UINT32_MAX)
    {
      return false;
    }
    timestamps[count++] = offset;
  }
  *trace = (AperiodicArrivalTrace){ .timestamps = timestamps, .outcomes = outcomes,
                                    .count = count, .window_us = window_us };
  return true;
}

bool aperiodic_trace_service(AperiodicArrivalTrace *trace, uint32_t now,
                             AperiodicArrivalOffer offer, uint32_t *next_us)
{
  if (trace->deferred && !time_reached_us(now, trace->retry_us))
  {
    *next_us = trace->retry_us;
    return true;
  }
  trace->deferred = false;
  for (unsigned i = 0; i < APERIODIC_ISR_BATCH_LIMIT && trace->offered < trace->count; ++i)
  {
    const size_t index = trace->offered;
    const uint32_t scheduled = trace->epoch_us + trace->timestamps[index];
    if (!time_reached_us(now, scheduled))
    {
      break;
    }
    AperiodicArrivalSample sample = { .offset_us = trace->timestamps[index] };
    if (trace->window_us != 0U)
    {
      sample.actual_us = time_now_us();
      if (time_reached_us(sample.actual_us, trace->epoch_us + trace->window_us))
      {
        return false;
      }
    }
    offer((uint32_t)index + 1U, scheduled, &sample);
    /* Reconstruct the planned offset from the seed when reading the completed trace. */
    trace->timestamps[index] = sample.actual_us;
    trace->outcomes[index] = sample.occupancy | (sample.status == ARRIVAL_REJECTED ? OUTCOME_REJECTED : 0U);
    ++trace->offered;
  }
  if (trace->offered == trace->count)
  {
    return false;
  }
  *next_us = trace->epoch_us + trace->timestamps[trace->offered];
  if (time_reached_us(now, *next_us))
  {
    ++trace->deferred_batches;
    trace->deferred = true;
    trace->retry_us = now + APERIODIC_ISR_RETRY_US;
    *next_us = trace->retry_us;
  }
  return true;
}
