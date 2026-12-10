#include "scheduler_sporadic.h"

static void refresh_budget(SporadicServer *server, uint32_t now)
{
    server->available_budget += sporadic_replenishment_take_due(&server->replenishments, now);
    server->last_now = now;
}

static void update_idle_state(SporadicServer *server)
{
    if (!server->has_work) {
        server->state = SPORADIC_NO_WORK;
    } else if (server->available_budget == 0u) {
        server->state = SPORADIC_WAITING_REPLENISHMENT;
    } else if (server->state != SPORADIC_PREEMPTED) {
        server->state = SPORADIC_READY;
    }
}

bool sporadic_server_init(SporadicServer *server, SporadicServerConfig config, uint32_t now)
{
    if (config.budget == 0u || config.budget > config.period ||
        config.period >= SPORADIC_TIME_HALF_RANGE || config.replenishment_capacity == 0u ||
        config.replenishment_capacity > SPORADIC_REPLENISHMENT_MAX) {
        return false;
    }

    *server = (SporadicServer){
        .config = config,
        .available_budget = config.budget,
        .last_now = now,
        .state = SPORADIC_NO_WORK
    };
    sporadic_replenishment_init(&server->replenishments, config.replenishment_capacity);
    return true;
}

bool sporadic_server_advance(SporadicServer *server, uint32_t now)
{
    if (!sporadic_time_reached(now, server->last_now) ||
        (server->state == SPORADIC_RUNNING && !sporadic_time_reached(now, server->dispatch_at))) {
        return false;
    }

    refresh_budget(server, now);
    if (server->state != SPORADIC_RUNNING) {
        update_idle_state(server);
    }
    return true;
}

bool sporadic_server_set_work(SporadicServer *server, uint32_t now, bool has_work)
{
    if (server->state == SPORADIC_RUNNING || !sporadic_time_reached(now, server->last_now)) {
        return false;
    }

    refresh_budget(server, now);
    server->has_work = has_work;
    update_idle_state(server);
    return true;
}

bool sporadic_server_can_dispatch(const SporadicServer *server)
{
    return server->state != SPORADIC_RUNNING && server->has_work && server->available_budget != 0u;
}

bool sporadic_server_dispatch(SporadicServer *server, uint32_t now, uint32_t *grant)
{
    if (server->state == SPORADIC_RUNNING || !server->has_work ||
        !sporadic_time_reached(now, server->last_now)) {
        return false;
    }
    if (server->available_budget == 0u &&
        (server->replenishments.count == 0u ||
         !sporadic_time_reached(now, server->replenishments.entries[0].due))) {
        return false;
    }

    refresh_budget(server, now);
    server->dispatch_at = now;
    server->dispatch_grant = server->available_budget;
    server->state = SPORADIC_RUNNING;
    *grant = server->dispatch_grant;
    return true;
}

bool sporadic_server_stop(SporadicServer *server, uint32_t now, uint32_t executed,
                          SporadicStopReason reason)
{
    const uint32_t elapsed = now - server->dispatch_at;
    const uint32_t grant = server->dispatch_grant;

    if (server->state != SPORADIC_RUNNING || !sporadic_time_reached(now, server->last_now) ||
        elapsed >= SPORADIC_TIME_HALF_RANGE || executed > elapsed || executed > grant ||
        (unsigned)reason > SPORADIC_STOP_CHECKPOINT ||
        (reason == SPORADIC_STOP_LIMIT && executed != grant)) {
        return false;
    }

    refresh_budget(server, now);
    if (executed != 0u) {
        /* Refill at dispatch + period, plus any uncharged part of the span. */
        const uint32_t delay = server->config.period - executed;

        server->available_budget -= executed;
        server->total_executed += executed;
        if (delay == 0u) {
            server->available_budget += executed;
        } else {
            sporadic_replenishment_insert(&server->replenishments, now, now + delay, executed);
        }
    }

    server->dispatch_grant = 0u;
    server->has_work = reason != SPORADIC_STOP_SUSPEND;
    server->state = reason == SPORADIC_STOP_PREEMPT ? SPORADIC_PREEMPTED : SPORADIC_READY;
    update_idle_state(server);
    if (executed == grant && server->available_budget == 0u) {
        ++server->exhaustion_count;
        if (server->has_work) {
            server->state = SPORADIC_BUDGET_EXHAUSTED;
        }
    }
    return true;
}

bool sporadic_server_next_replenishment(const SporadicServer *server, uint32_t *due)
{
    return sporadic_replenishment_next(&server->replenishments, due);
}

bool sporadic_units_from_us(uint32_t us, uint32_t units_per_us, uint32_t *units)
{
    const uint64_t converted = (uint64_t)us * units_per_us;

    if (units_per_us == 0u || converted > UINT32_MAX) {
        return false;
    }
    *units = (uint32_t)converted;
    return true;
}
