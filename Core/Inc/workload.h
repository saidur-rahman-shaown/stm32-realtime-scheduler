#ifndef WORKLOAD_H
#define WORKLOAD_H

#include <stdbool.h>
#include <stdint.h>

/* Execute a fixed number of integer iterations with the caller's interrupt mask. */
void workload_run(uint32_t iterations);

enum { WORKLOAD_CHUNK_ITERATIONS = 256 };

typedef struct {
  uint32_t index;
  uint32_t accumulator;
} WorkloadProgress;

void workload_begin(WorkloadProgress *progress);
/* Advance by at most WORKLOAD_CHUNK_ITERATIONS. Return true on completion. */
bool workload_step(WorkloadProgress *progress, uint32_t iterations);
void workload_run_chunked(uint32_t iterations);

#endif
