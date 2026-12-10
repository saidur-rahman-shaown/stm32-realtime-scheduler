#ifndef SCHEDULER_SPORADIC_H
#define SCHEDULER_SPORADIC_H

#include "sporadic_replenishment.h"

enum {
    SPORADIC_DEFAULT_BUDGET_US = 2000,
    SPORADIC_DEFAULT_PERIOD_US = 10000
};

typedef enum {
    SPORADIC_NO_WORK,
    SPORADIC_READY,
    SPORADIC_RUNNING,
    SPORADIC_PREEMPTED,
    SPORADIC_BUDGET_EXHAUSTED,
    SPORADIC_WAITING_REPLENISHMENT
} SporadicServerState;

typedef enum {
    SPORADIC_STOP_PREEMPT,
    SPORADIC_STOP_SUSPEND,
    SPORADIC_STOP_LIMIT,
    SPORADIC_STOP_CHECKPOINT
} SporadicStopReason;

typedef struct {
    uint32_t budget;
    uint32_t period;
    uint8_t replenishment_capacity;
} SporadicServerConfig;

/* Read-only to callers. While running, available_budget includes the unsettled
 * dispatch grant. replenishments.pending_budget is consumed credit still owed.
 */
typedef struct {
    SporadicServerConfig config;
    SporadicReplenishmentQueue replenishments;
    uint64_t total_executed;
    uint32_t available_budget;
    uint32_t exhaustion_count;
    uint32_t last_now;
    uint32_t dispatch_at;
    uint32_t dispatch_grant;
    SporadicServerState state;
    bool has_work;
} SporadicServer;

/* The caller serializes events and supplies timestamps and execution in the
 * same unit. Timestamp deltas, including a dispatch duration, must be < 2^31.
 * A failed operation leaves an initialized server unchanged.
 */
bool sporadic_server_init(SporadicServer *server, SporadicServerConfig config, uint32_t now);
bool sporadic_server_advance(SporadicServer *server, uint32_t now);
bool sporadic_server_set_work(SporadicServer *server, uint32_t now, bool has_work);
bool sporadic_server_can_dispatch(const SporadicServer *server);
bool sporadic_server_dispatch(SporadicServer *server, uint32_t now, uint32_t *grant);

/* Settle one dispatch. LIMIT requires the full grant. SUSPEND means no runnable
 * work remains. CHECKPOINT yields the current grant while retaining work.
 * The caller must enforce the grant before the worker can execute beyond it.
 */
bool sporadic_server_stop(SporadicServer *server, uint32_t now, uint32_t executed,
                          SporadicStopReason reason);
bool sporadic_server_next_replenishment(const SporadicServer *server, uint32_t *due);
bool sporadic_units_from_us(uint32_t us, uint32_t units_per_us, uint32_t *units);

#endif
