#include "scheduler_sporadic.h"
#include "scheduler_rms.h"
#include "workload.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <math.h>
#include <stdio.h>

static uint32_t next_replenishment(const SporadicServer *server)
{
    uint32_t due;
    assert(sporadic_server_next_replenishment(server, &due));
    return due;
}

static void start(SporadicServer *server, uint32_t now, uint32_t expected_grant)
{
    uint32_t grant;
    assert(sporadic_server_dispatch(server, now, &grant));
    assert(grant == expected_grant);
    assert(server->state == SPORADIC_RUNNING && !sporadic_server_can_dispatch(server));
}

static void test_adversarial_boundaries(void)
{
    SporadicServer server;
    uint32_t unused = 123;
    assert(sporadic_server_init(&server, (SporadicServerConfig){2, 10, 4}, 0));
    assert(server.available_budget == 2 && server.state == SPORADIC_NO_WORK);
    assert(!sporadic_server_next_replenishment(&server, &unused) && unused == 123);
    assert(!sporadic_server_dispatch(&server, 0, &unused));
    assert(sporadic_server_set_work(&server, 8, true));
    start(&server, 8, 2);
    assert(sporadic_server_stop(&server, 10, 2, SPORADIC_STOP_LIMIT));
    assert(server.state == SPORADIC_BUDGET_EXHAUSTED && server.exhaustion_count == 1);
    assert(next_replenishment(&server) == 18);
    /* Boundary at 10 would refill a Deferrable Server and allow a second burst. */
    assert(!sporadic_server_dispatch(&server, 10, &unused));
    assert(sporadic_server_set_work(&server, 11, true));
    assert(server.state == SPORADIC_WAITING_REPLENISHMENT);
    assert(!sporadic_server_dispatch(&server, 17, &unused));
    start(&server, 18, 2);
    assert(sporadic_server_stop(&server, 20, 2, SPORADIC_STOP_LIMIT));
    assert(sporadic_server_advance(&server, 27));
    assert(server.available_budget == 0);
    start(&server, 28, 2);
    assert(sporadic_server_stop(&server, 29, 1, SPORADIC_STOP_SUSPEND));
    assert(server.state == SPORADIC_NO_WORK && server.total_executed == 5);
    assert(sporadic_server_advance(&server, 38));
    assert(server.available_budget == 2 && server.exhaustion_count == 2);
}

static void test_preempt_suspend_and_due_while_running(void)
{
    SporadicServer server;
    assert(sporadic_server_init(&server, (SporadicServerConfig){6, 10, 4}, 100));
    assert(sporadic_server_set_work(&server, 100, true));
    assert(server.state == SPORADIC_READY);
    start(&server, 100, 6);
    assert(sporadic_server_stop(&server, 102, 2, SPORADIC_STOP_PREEMPT));
    assert(server.state == SPORADIC_PREEMPTED && server.available_budget == 4);
    assert(server.total_executed == 2 && next_replenishment(&server) == 110);
    assert(sporadic_server_advance(&server, 107));
    assert(server.total_executed == 2 && server.state == SPORADIC_PREEMPTED);
    start(&server, 108, 4);
    assert(sporadic_server_advance(&server, 110));
    assert(server.available_budget == 6 && server.dispatch_grant == 4);
    assert(!sporadic_server_stop(&server, 114, 5, SPORADIC_STOP_PREEMPT));
    assert(!sporadic_server_set_work(&server, 114, false));
    assert(server.last_now == 110 && server.state == SPORADIC_RUNNING);
    assert(sporadic_server_stop(&server, 113, 4, SPORADIC_STOP_LIMIT));
    /* One uncharged unit postpones the refill from 118 to 119. */
    assert(next_replenishment(&server) == 119 && server.exhaustion_count == 0);
    start(&server, 113, 2);
    assert(sporadic_server_stop(&server, 114, 1, SPORADIC_STOP_SUSPEND));
    assert(server.replenishments.count == 2 && server.available_budget == 1);
    assert(sporadic_server_advance(&server, 119));
    assert(server.available_budget == 5 && next_replenishment(&server) == 123);
    assert(sporadic_server_advance(&server, 124));
    assert(server.available_budget == 6 && server.total_executed == 7);
    assert(server.state == SPORADIC_NO_WORK && !sporadic_server_can_dispatch(&server));
}

static void test_wrap_and_bad_inputs(void)
{
    SporadicServer server;
    uint32_t units = 0;
    const uint32_t near_wrap = UINT32_MAX - 3u;
    assert(!sporadic_server_init(&server, (SporadicServerConfig){0, 10, 1}, near_wrap));
    assert(!sporadic_server_init(&server, (SporadicServerConfig){11, 10, 1}, near_wrap));
    assert(!sporadic_server_init(&server, (SporadicServerConfig){1, SPORADIC_TIME_HALF_RANGE, 1}, near_wrap));
    assert(!sporadic_server_init(&server, (SporadicServerConfig){1, 10, 0}, near_wrap));
    assert(!sporadic_server_init(&server, (SporadicServerConfig){1, 10, SPORADIC_REPLENISHMENT_MAX + 1}, near_wrap));
    assert(sporadic_units_from_us(SPORADIC_DEFAULT_BUDGET_US, 180, &units) && units == 360000);
    assert(sporadic_units_from_us(SPORADIC_DEFAULT_PERIOD_US, 180, &units) && units == 1800000);
    assert(!sporadic_units_from_us(UINT32_MAX, 180, &units) && units == 1800000);
    assert(!sporadic_units_from_us(1000, 0, &units));
    assert(sporadic_server_init(&server, (SporadicServerConfig){5, 10, 4}, near_wrap));
    assert(!sporadic_server_advance(&server, near_wrap - 1));
    assert(!sporadic_server_advance(&server, near_wrap + SPORADIC_TIME_HALF_RANGE));
    assert(sporadic_server_set_work(&server, near_wrap, true));
    start(&server, near_wrap, 5);
    assert(!sporadic_server_stop(&server, near_wrap + 1, 2, SPORADIC_STOP_CHECKPOINT));
    assert(!sporadic_server_stop(&server, near_wrap + 2, 2, SPORADIC_STOP_LIMIT));
    assert(!sporadic_server_stop(&server, near_wrap + 2, 2, (SporadicStopReason)-1));
    assert(sporadic_server_stop(&server, near_wrap + 2, 2, SPORADIC_STOP_CHECKPOINT));
    start(&server, 1, 3);
    assert(sporadic_server_stop(&server, 4, 3, SPORADIC_STOP_LIMIT));
    assert(next_replenishment(&server) == 6);
    assert(sporadic_server_advance(&server, 5) && !sporadic_server_can_dispatch(&server));
    assert(sporadic_server_advance(&server, 6) && server.available_budget == 2);
    assert(next_replenishment(&server) == 11);
    assert(sporadic_server_advance(&server, 11) && server.available_budget == 5);

    assert(sporadic_server_init(&server, (SporadicServerConfig){4, 4, 1}, 0));
    assert(sporadic_server_set_work(&server, 0, true));
    start(&server, 0, 4);
    assert(sporadic_server_stop(&server, 4, 4, SPORADIC_STOP_LIMIT));
    assert(server.available_budget == 4 && server.exhaustion_count == 0);
    assert(!sporadic_server_next_replenishment(&server, &units));
}

static void test_queue_and_simultaneous_events(void)
{
    SporadicReplenishmentQueue queue;
    sporadic_replenishment_init(&queue, 2);
    sporadic_replenishment_insert(&queue, UINT32_MAX, 5, 1);
    sporadic_replenishment_insert(&queue, UINT32_MAX, 2, 2);
    sporadic_replenishment_insert(&queue, UINT32_MAX, 2, 3);
    sporadic_replenishment_insert(&queue, UINT32_MAX, 4, 4);
    sporadic_replenishment_insert(&queue, UINT32_MAX, 6, 5);
    assert(queue.delayed_merges == 2 && queue.count == 2 && queue.pending_budget == 15);
    assert(sporadic_replenishment_take_due(&queue, 1) == 0);
    assert(sporadic_replenishment_take_due(&queue, 3) == 5);
    assert(sporadic_replenishment_take_due(&queue, 5) == 0);
    assert(sporadic_replenishment_take_due(&queue, 6) == 10 && queue.pending_budget == 0);

    SporadicServer server;
    assert(sporadic_server_init(&server, (SporadicServerConfig){4, 10, 1}, 0));
    assert(sporadic_server_set_work(&server, 0, true));
    start(&server, 0, 4);
    assert(sporadic_server_stop(&server, 1, 1, SPORADIC_STOP_PREEMPT));
    start(&server, 4, 3);
    assert(sporadic_server_stop(&server, 7, 3, SPORADIC_STOP_SUSPEND));
    assert(server.replenishments.delayed_merges == 1 && next_replenishment(&server) == 14);
    assert(sporadic_server_advance(&server, 13) && server.available_budget == 0);
    /* Opposite event order (arrival before explicit refill) gives the same grant. */
    assert(sporadic_server_set_work(&server, 14, true));
    assert(sporadic_server_advance(&server, 14));
    start(&server, 14, 4);
    assert(sporadic_server_stop(&server, 14, 0, SPORADIC_STOP_CHECKPOINT));
    assert(server.replenishments.count == 0 && server.total_executed == 4);
}

enum { ORACLE_BUDGET = 11, ORACLE_PERIOD = 53, RANDOM_EVENTS = 100000 };

static uint32_t random_next(uint32_t *seed)
{
    *seed = *seed * UINT32_C(1664525) + UINT32_C(1013904223);
    return *seed >> 8;
}

/* Independent reference: one 64-bit eligibility time per conceptual unit.
 * It never delays for space, so a capacity-limited implementation can return
 * less credit. The activation history uses independent per-dispatch demands.
 */
static uint32_t eligible_units(const uint64_t units[], uint64_t now)
{
    uint32_t count = 0;
    for (unsigned i = 0; i < ORACLE_BUDGET; ++i) {
        count += units[i] <= now;
    }
    return count;
}

static void test_randomized(uint8_t capacity, uint32_t seed)
{
    const uint32_t initial_seed = seed;
    SporadicServer server;
    uint64_t units[ORACLE_BUDGET] = {0};
    uint64_t activations[ORACLE_PERIOD] = {0};
    uint32_t activation_demands[ORACLE_PERIOD] = {0};
    uint64_t now = UINT64_C(0xfffffff0);
    uint64_t executed_total = 0;
    unsigned positive_dispatches = 0;
    assert(sporadic_server_init(&server, (SporadicServerConfig){ORACLE_BUDGET, ORACLE_PERIOD, capacity}, (uint32_t)now));
    for (unsigned event = 0; event < RANDOM_EVENTS; ++event) {
        now += random_next(&seed) % 8u;
        assert(sporadic_server_advance(&server, (uint32_t)now));
        assert(sporadic_server_set_work(&server, (uint32_t)now, random_next(&seed) % 7u != 0u));
        assert(server.available_budget <= eligible_units(units, now));
        if (capacity == SPORADIC_REPLENISHMENT_MAX) {
            assert(server.available_budget == eligible_units(units, now));
        }
        if (sporadic_server_can_dispatch(&server)) {
            const uint64_t activation = now;
            const uint32_t grant = server.available_budget;
            const uint32_t used = random_next(&seed) % (grant + 1);
            now += used + random_next(&seed) % 5u;
            start(&server, (uint32_t)activation, grant);
            const SporadicStopReason reason = used == grant ? SPORADIC_STOP_LIMIT :
                (random_next(&seed) % 2u == 0u ? SPORADIC_STOP_PREEMPT : SPORADIC_STOP_SUSPEND);
            assert(sporadic_server_stop(&server, (uint32_t)now, used, reason));
            executed_total += used;

            uint32_t placed = 0;
            for (unsigned unit = 0; unit < ORACLE_BUDGET && placed < used; ++unit) {
                if (units[unit] <= activation) {
                    units[unit] = now - used + ORACLE_PERIOD;
                    ++placed;
                }
            }
            assert(placed == used);
            if (used != 0u) {
                const unsigned index = positive_dispatches % ORACLE_PERIOD;
                activations[index] = activation;
                activation_demands[index] = used;
                ++positive_dispatches;
                uint32_t window_demand = 0;
                /* Positive dispatches start at least one unit apart. At most
                 * ORACLE_PERIOD starts can contribute to this half-open window. */
                for (unsigned i = 0; i < ORACLE_PERIOD; ++i) {
                    if (activation - activations[i] < ORACLE_PERIOD) {
                        window_demand += activation_demands[i];
                    }
                }
                assert(window_demand <= ORACLE_BUDGET);
            }
        }

        const SporadicReplenishmentQueue *queue = &server.replenishments;
        uint32_t total_pending = 0;
        uint32_t previous = 0;
        for (unsigned i = 0; i < queue->count; ++i) {
            const uint32_t offset = queue->entries[i].due - (uint32_t)now;
            assert(offset > previous && offset <= ORACLE_PERIOD && queue->entries[i].amount > 0);
            previous = offset;
            total_pending += queue->entries[i].amount;
        }
        assert(queue->count <= capacity && total_pending == queue->pending_budget);
        assert(server.total_executed == executed_total && server.available_budget + total_pending == ORACLE_BUDGET);
        assert(server.available_budget <= eligible_units(units, now));
        if (capacity == SPORADIC_REPLENISHMENT_MAX) {
            assert(server.available_budget == eligible_units(units, now));
        }
    }

    assert(now > UINT32_MAX && positive_dispatches > 1000);
    assert((server.replenishments.delayed_merges > 0) == (capacity < ORACLE_BUDGET));
    printf("random capacity=%u seed=0x%08lx events=%u charged_dispatches=%u delayed_merges=%lu\n",
           (unsigned)capacity, (unsigned long)initial_seed, (unsigned)RANDOM_EVENTS, positive_dispatches,
           (unsigned long)server.replenishments.delayed_merges);
}

static void test_ideal_schedule(void)
{
    const SporadicServerConfig config = {SPORADIC_DEFAULT_BUDGET_US, SPORADIC_DEFAULT_PERIOD_US,
                                         SPORADIC_REPLENISHMENT_MAX};
    TaskConfig reservation = *tasks_get_config(TASK_APERIODIC);
    reservation.type = TASK_PERIODIC;
    reservation.execution_budget_us = config.budget;
    reservation.period_us = config.period;
    reservation.relative_deadline_us = config.period;
    const TaskConfig *order[] = {tasks_get_config(TASK_3), tasks_get_config(TASK_2),
                                 &reservation, tasks_get_config(TASK_1)};
    const TaskId ids[] = {TASK_1, TASK_APERIODIC, TASK_2, TASK_3};
    const uint32_t bounds[] = {1000, 3000, 6000, 14000};
    const uint32_t expected_jobs[] = {10, 10, 5, 2};
    const uint32_t expected_max[] = {1000, 3000, 6000, 14000};
    const char *expected_frames[] = {
        "1SS2223333", "1SS3......", "1SS222....", "1SS.......", "1SS222....",
        "1SS33333..", "1SS222....", "1SS.......", "1SS222....", "1SS......."
    };
    unsigned priorities[TASK_COUNT];
    assert(rms_assign_priorities(order, TASK_COUNT, 8, priorities));
    assert(fabs(rms_utilization(order, TASK_COUNT) - 0.55) < 0.000001);
    assert(fabs(rms_utilization_bound(TASK_COUNT) - 0.7568284600) < 0.000001);
    for (unsigned rank = 0; rank < TASK_COUNT; ++rank) {
        uint32_t response;
        assert(order[rank]->id == ids[rank] && priorities[rank] == 11u - rank);
        assert(rms_response_time_us(order, rank, &response) == RMS_RESPONSE_WITHIN_DEADLINE);
        assert(response == bounds[rank]);
    }

    SporadicServer server;
    uint32_t remaining[TASK_COUNT] = {0};
    uint32_t release[TASK_COUNT] = {0};
    uint32_t done[TASK_COUNT] = {0};
    uint32_t max_response[TASK_COUNT] = {0};
    uint32_t used = 0;
    uint32_t grant = 0;
    assert(sporadic_server_init(&server, config, 0));
    for (uint32_t tick = 0; tick < 100; ++tick) {
        const uint32_t now = tick * 1000u;
        assert(sporadic_server_advance(&server, now));
        for (unsigned rank = 0; rank < TASK_COUNT; ++rank) {
            if (now % order[rank]->period_us == 0u) {
                assert(remaining[rank] == 0);
                remaining[rank] = tasks_get_config(ids[rank])->execution_budget_us;
                release[rank] = now;
                if (ids[rank] == TASK_APERIODIC) {
                    assert(sporadic_server_set_work(&server, now, true));
                }
            }
        }
        if (server.state == SPORADIC_RUNNING && remaining[0] > 0) {
            assert(sporadic_server_stop(&server, now, used, SPORADIC_STOP_PREEMPT));
        }
        unsigned rank = 0;
        while (rank < TASK_COUNT && (remaining[rank] == 0 ||
               (ids[rank] == TASK_APERIODIC && server.state != SPORADIC_RUNNING &&
                !sporadic_server_can_dispatch(&server)))) {
            ++rank;
        }
        static const char timeline[] = "1S23.";
        assert(timeline[rank] == expected_frames[tick / 10][tick % 10]);
        if (rank == TASK_COUNT) {
            continue;
        }
        const bool aperiodic = ids[rank] == TASK_APERIODIC;
        if (aperiodic) {
            if (server.state != SPORADIC_RUNNING) {
                assert(sporadic_server_dispatch(&server, now, &grant));
                used = 0;
            }
            used += 1000;
            assert(used <= grant);
        }
        assert(remaining[rank] >= 1000);
        remaining[rank] -= 1000;
        if (aperiodic && (remaining[rank] == 0 || used == grant)) {
            const SporadicStopReason reason = remaining[rank] == 0 ? SPORADIC_STOP_SUSPEND : SPORADIC_STOP_LIMIT;
            assert(sporadic_server_stop(&server, now + 1000, used, reason));
        }
        if (remaining[rank] == 0) {
            const uint32_t response = now + 1000 - release[rank];
            ++done[rank];
            if (response > max_response[rank]) {
                max_response[rank] = response;
            }
            if (aperiodic) {
                assert(response == 3000);
            }
        }
    }
    for (unsigned rank = 0; rank < TASK_COUNT; ++rank) {
        assert(done[rank] == expected_jobs[rank] && max_response[rank] == expected_max[rank]);
    }
    assert(server.total_executed == 20000 && server.exhaustion_count == 10);
    puts("100 ms ideal schedule passed: 10/10/5/2 jobs, max R 1/3/6/14 ms in priority order");
}

int main(void)
{
    WorkloadProgress split;
    uint32_t expected_state = 0xA341316CU;
    const uint32_t count = 3 * WORKLOAD_CHUNK_ITERATIONS + 17;
    for (uint32_t index = 0; index < count; ++index) {
        expected_state ^= expected_state << 13U;
        expected_state ^= expected_state >> 17U;
        expected_state ^= expected_state << 5U;
    }
    workload_begin(&split);
    assert(!workload_step(&split, count) && split.index == WORKLOAD_CHUNK_ITERATIONS);
    assert(!workload_step(&split, count) && split.index == 2 * WORKLOAD_CHUNK_ITERATIONS);
    assert(!workload_step(&split, count) && split.index == 3 * WORKLOAD_CHUNK_ITERATIONS);
    assert(workload_step(&split, count) && split.index == count && split.accumulator == expected_state);
    test_adversarial_boundaries();
    test_preempt_suspend_and_due_while_running();
    test_wrap_and_bad_inputs();
    test_queue_and_simultaneous_events();
    test_randomized(SPORADIC_REPLENISHMENT_MAX, UINT32_C(0x1ac7fc31));
    test_randomized(2, UINT32_C(0x5eed9afe));
    test_ideal_schedule();
    puts("Phase 7A policy and replenishment tests passed");
    return 0;
}
