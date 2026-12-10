#include "sporadic_experiment.h"

#include "scheduler.h"
#include "mixed_config.h"
#include "sporadic_runtime.h"
#include "timebase.h"
#include "uart_dma_tx.h"
#include "workload.h"

#include <stdio.h>

static uint32_t drain_until_us;
static BackgroundSnapshot final;

bool sporadic_experiment_init(void)
{
#ifdef REALTIME_PHASE8
  return sporadic_runtime_init(MIXED_SERVER_BUDGET_US);
#else
  return sporadic_runtime_init(REALTIME_SPORADIC_BUDGET_US);
#endif
}

Tim2EventSource sporadic_experiment_prepare(uint32_t epoch_us, uint32_t cutoff_us)
{
  drain_until_us = cutoff_us + MIXED_DRAIN_US;
  sporadic_runtime_start(epoch_us, cutoff_us, drain_until_us);
  return (Tim2EventSource){.first_us = drain_until_us, .service = sporadic_runtime_service};
}

bool sporadic_experiment_drain_expired(uint32_t now_us)
{
  return time_reached_us(now_us, drain_until_us);
}

static uint32_t hash_word(uint32_t hash, uint32_t word)
{
  for (unsigned shift = 0; shift < 32U; shift += 8U)
  {
    hash = (hash ^ ((word >> shift) & 255U)) * UINT32_C(16777619);
  }
  return hash;
}

void sporadic_experiment_report(char *line, size_t capacity, bool (*send)(const char *, unsigned))
{
  const SporadicServer *server = sporadic_runtime_policy();
  const SporadicRuntimeStats *stats = sporadic_runtime_stats();
  sporadic_runtime_final_snapshot(&final);
  size_t count;
  const SporadicEvent *events = sporadic_runtime_events(&count);
  if (!send("\r\nSporadic audit v2\r\n", 0U))
  {
    return;
  }
  snprintf(line, capacity,
           "budget=%lu,period=%lu,capacity=%u,cycles_per_us=%u,guard=%u,min_grant=%u,chunk=%u,iterations=%lu,events=%u,value_bits=%u\r\n",
           (unsigned long)server->config.budget, (unsigned long)server->config.period,
           (unsigned)server->config.replenishment_capacity, SPORADIC_CYCLES_PER_US, SPORADIC_GUARD_CYCLES,
           SPORADIC_MIN_GRANT, WORKLOAD_CHUNK_ITERATIONS, (unsigned long)sporadic_runtime_iterations(), (unsigned)count, (unsigned)SPORADIC_VALUE_BITS);
  if (!send(line, 0U)) return;
  snprintf(line, capacity,
           "scheduled=%lu,scheduled_window=%lu,charged=%lu,charged_window=%lu,chunk_cycles=%lu,tim2_cycles=%lu,preemptions=%lu,suspensions=%lu,unusable=%lu,core_exhaustions=%lu,peak_replenishments=%lu,merges=%lu\r\n",
           (unsigned long)stats->scheduled_cycles, (unsigned long)stats->scheduled_window_cycles,
           (unsigned long)stats->charged_cycles, (unsigned long)stats->charged_window_cycles,
           (unsigned long)stats->chunk_cycles, (unsigned long)stats->tim2_cycles,
           (unsigned long)stats->preemptions, (unsigned long)stats->suspensions, (unsigned long)stats->unusable_grants,
           (unsigned long)server->exhaustion_count, (unsigned long)stats->peak_replenishments,
           (unsigned long)server->replenishments.delayed_merges);
  if (!send(line, 0U)) return;
  snprintf(line, capacity,
           "failure=%lu,overruns=%lu,dropped=%lu,max_alarm_to_stop=%lu,max_alarm_late_us=%lu,max_chunk=%lu,timeout=%u,periodic_active=%u,executing=%lu,pending=%lu,server_stack_words=%lu,reporter_stack_words=%lu,heap_min=%lu\r\n",
           (unsigned long)stats->failure, (unsigned long)stats->overruns, (unsigned long)stats->log_dropped,
           (unsigned long)stats->max_alarm_to_stop_cycles, (unsigned long)stats->max_alarm_late_us,
           (unsigned long)stats->max_chunk_cycles, (unsigned)sporadic_runtime_timed_out(), (unsigned)scheduler_has_active_jobs(),
           (unsigned long)final.executing_id, (unsigned long)final.counts.pending,
           (unsigned long)sporadic_runtime_stack_words(), (unsigned long)uxTaskGetStackHighWaterMark(NULL),
           (unsigned long)xPortGetMinimumEverFreeHeapSize());
  if (!send(line, 0U)) return;
  for (unsigned i = 0; i < final.counts.pending; ++i)
  {
    snprintf(line, capacity, "unfinished_id=%lu\r\n", (unsigned long)final.pending_ids[i]);
    if (!send(line, 0U)) return;
  }
  const SporadicAuditTerminal *terminal = sporadic_runtime_terminal();
  const SporadicAuditSnapshot *snapshots[] = {&terminal->failure, &terminal->cutoff, &terminal->final};
  uint32_t hash = UINT32_C(2166136261);
  for (unsigned i = 0; i < 3; ++i)
  {
    const SporadicAuditSnapshot *item = snapshots[i];
    const uint32_t words[] = {item->present, item->cycles, item->ordinal, item->credit, item->job_id,
      item->remaining, item->job_cycles, item->grant, item->used, item->steps, item->charged, item->merges, item->count};
    for (unsigned j = 0; j < sizeof words / sizeof words[0]; ++j)
      hash = hash_word(hash, words[j]);
    snprintf(line, capacity, "snapshot=%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\r\n",
             i, (unsigned long)item->present, (unsigned long)item->cycles, (unsigned long)item->ordinal,
             (unsigned long)item->credit, (unsigned long)item->job_id, (unsigned long)item->remaining,
             (unsigned long)item->job_cycles, (unsigned long)item->grant, (unsigned long)item->used,
             (unsigned long)item->steps, (unsigned long)item->charged, (unsigned long)item->merges,
             (unsigned long)item->count);
    if (!send(line, 0U)) return;
    for (unsigned j = 0; j < item->count; ++j)
    {
      hash = hash_word(hash_word(hash, item->pending[j].due), item->pending[j].amount);
      snprintf(line, capacity, "cohort=%lu,%lu\r\n", (unsigned long)item->pending[j].due,
               (unsigned long)item->pending[j].amount);
      if (!send(line, 0U)) return;
    }
  }
  hash = hash_word(hash_word(hash_word(hash, terminal->timeout_present), terminal->timeout_cycles), terminal->end_present);
  snprintf(line, capacity, "terminal=%lu,%lu,%lu\r\n", (unsigned long)terminal->timeout_present,
           (unsigned long)terminal->timeout_cycles, (unsigned long)terminal->end_present);
  if (!send(line, 0U) || !send("cycles,payload\r\n", 0U)) return;
  for (size_t i = 0; i < count; ++i)
  {
    hash = hash_word(hash_word(hash, events[i].cycles), events[i].payload);
    snprintf(line, capacity, "%08lx,%08lx\r\n", (unsigned long)events[i].cycles, (unsigned long)events[i].payload);
    if (!send(line, 1U)) return;
  }
  const UartDmaTxStats tx = uart_dma_tx_stats();
  snprintf(line, capacity, "audit_end=%u,hash=%lu,dma_errors=%lu,dma_rows_at_risk=%lu\r\n",
           (unsigned)count, (unsigned long)hash, (unsigned long)tx.errors, (unsigned long)tx.records_at_risk);
  (void)send(line, 0U);
}
