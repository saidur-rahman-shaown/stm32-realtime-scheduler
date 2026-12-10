#include "workload.h"

static volatile uint32_t workload_sink;

static inline __attribute__((always_inline)) uint32_t workload_iteration(uint32_t state)
{
  state ^= state << 13U;
  state ^= state >> 17U;
  state ^= state << 5U;
  return state;
}

__attribute__((noinline))
void workload_run(uint32_t iterations)
{
  uint32_t state = 0xA341316CU;

  for (uint32_t i = 0; i < iterations; ++i)
  {
    state = workload_iteration(state);
  }

  workload_sink = state;
}

void workload_begin(WorkloadProgress *progress)
{
  *progress = (WorkloadProgress){.accumulator = 0xA341316CU};
}

__attribute__((noinline))
bool workload_step(WorkloadProgress *progress, uint32_t iterations)
{
  const uint32_t remaining = iterations - progress->index;
  const uint32_t count = remaining < WORKLOAD_CHUNK_ITERATIONS ? remaining : WORKLOAD_CHUNK_ITERATIONS;
  uint32_t state = progress->accumulator;
  for (uint32_t i = 0; i < count; ++i)
  {
    state = workload_iteration(state);
  }
  progress->accumulator = state;
  progress->index += count;
  if (progress->index == iterations)
  {
    workload_sink = state;
    return true;
  }
  return false;
}

void workload_run_chunked(uint32_t iterations)
{
  WorkloadProgress progress;
  workload_begin(&progress);
  while (!workload_step(&progress, iterations))
  {
  }
}
