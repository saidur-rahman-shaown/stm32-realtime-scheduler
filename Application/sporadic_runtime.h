#ifndef SPORADIC_RUNTIME_H
#define SPORADIC_RUNTIME_H

#include "scheduler_background.h"
#include "scheduler_sporadic.h"

#ifndef REALTIME_SPORADIC_MIN_USEFUL_CYCLES
#define REALTIME_SPORADIC_MIN_USEFUL_CYCLES 65536
#endif
#ifndef SPORADIC_EVENT_CAPACITY
#define SPORADIC_EVENT_CAPACITY 3072
#endif

enum {
  SPORADIC_CYCLES_PER_US = 180,
  SPORADIC_GUARD_CYCLES = 32768,
  SPORADIC_MIN_GRANT = SPORADIC_GUARD_CYCLES + REALTIME_SPORADIC_MIN_USEFUL_CYCLES,
#ifdef REALTIME_PHASE8
  SPORADIC_VALUE_BITS = 20
#else
  SPORADIC_VALUE_BITS = 19
#endif
};
#define SPORADIC_VALUE_MASK ((1U << SPORADIC_VALUE_BITS) - 1U)
#define SPORADIC_EXTRA_MAX ((1U << (28U - SPORADIC_VALUE_BITS)) - 1U)

typedef enum {
  SERVER_GRANT = 1, SERVER_PREEMPT, SERVER_CHECKPOINT, SERVER_COMPLETE_STOP,
  SERVER_ABORT_STOP, SERVER_REFILL
} SporadicEventKind;

typedef struct {
  uint32_t cycles;
  uint32_t payload;
} SporadicEvent;

typedef struct {
  uint32_t present, cycles, ordinal, credit, job_id, remaining, job_cycles;
  uint32_t grant, used, steps, charged, merges, count;
  SporadicReplenishment pending[SPORADIC_REPLENISHMENT_MAX];
} SporadicAuditSnapshot;

typedef struct {
  SporadicAuditSnapshot failure, cutoff, final;
  uint32_t timeout_present, timeout_cycles, end_present;
} SporadicAuditTerminal;

typedef struct {
  uint32_t scheduled_cycles;
  uint32_t scheduled_window_cycles;
  uint32_t charged_cycles;
  uint32_t charged_window_cycles;
  uint32_t chunk_cycles;
  uint32_t tim2_cycles;
  uint32_t preemptions;
  uint32_t suspensions;
  uint32_t unusable_grants;
  uint32_t overruns;
  uint32_t max_alarm_to_stop_cycles;
  uint32_t max_alarm_late_us;
  uint32_t max_chunk_cycles;
  uint32_t log_dropped;
  uint32_t failure;
  uint32_t peak_replenishments;
} SporadicRuntimeStats;

bool sporadic_runtime_init(uint32_t budget_us);
void sporadic_runtime_start(uint32_t epoch_us, uint32_t cutoff_us, uint32_t drain_until_us);
bool sporadic_runtime_offer_from_isr(uint32_t id, uint32_t scheduled, uint32_t actual,
                                     uint32_t *pending, BaseType_t *woken);
bool sporadic_runtime_service(uint32_t now, BaseType_t *woken, uint32_t *next_us);
void sporadic_runtime_cutoff(BackgroundSnapshot *snapshot, uint32_t observed_cycles);
void sporadic_runtime_final_snapshot(BackgroundSnapshot *snapshot);
void sporadic_runtime_finish(void);
AperiodicQueueStats sporadic_runtime_counts(void);
uint32_t sporadic_runtime_iterations(void);
void sporadic_runtime_switched_out(const void *task);
void sporadic_runtime_switched_in(const void *task);
uint32_t sporadic_runtime_irq_begin(void);
void sporadic_runtime_irq_end(uint32_t entry);

/* Capture fields are read only after finish and TIM2 dispatch stop. */
const SporadicRuntimeStats *sporadic_runtime_stats(void);
const SporadicServer *sporadic_runtime_policy(void);
const SporadicEvent *sporadic_runtime_events(size_t *count);
const SporadicAuditTerminal *sporadic_runtime_terminal(void);
uint32_t sporadic_runtime_stack_words(void);
bool sporadic_runtime_timed_out(void);

#endif
